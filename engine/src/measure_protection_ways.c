#include "measure_protection.h"

/* Is there only one way from the connector to the protection part? This is the definition of "One way" in
 * docs/measurements/protection.md.
 *
 * Nobody knows which pins of a part are connected. So each fitted part can connect all of its nets here. If the pin and the
 * protection part stay connected without one of the parts of the route, the line can go around this part. */

/* A route through these parts is a sure line, because they always conduct. */
static const char *const sure_words = "R,L,FB,F,";
/* These parts hold a line at a supply, such as a pull-up. They do not feed the supply from a line. */
static const char *const hold_words = "R,C,U,IC,";
static const char *const clamp_words = "D,";

typedef struct {
    const CpProtectPins *pins;
    const CpProtectRoute *route;
    uint32_t hops;      /* The number of its parts in series. */
    uint32_t connector;
    uint32_t without; /* A part of the route. */
    bool supplies;    /* A supply can be the end of a way. */
} Search;

/* A step of a way: through a part to a net. */
typedef struct {
    uint32_t part;
    uint32_t net;
} Step;

/* The nets that the search found, in the arrays of CpMeasure.passages. */
typedef struct {
    uint32_t *nets;   /* In the order of the search. */
    uint32_t *through; /* The part before each of them. */
    uint32_t *before; /* The place of the net before this part. */
    uint32_t *net_done; /* By the number of the net, or of the part. */
    uint32_t *part_done;
    uint32_t count;
} Found;

static Found start_found(CpMeasure *m, uint32_t net)
{
    CpMeasurePassages *store = &m->passages;
    Found found = {store->order, store->up, store->low, store->mark, store->root, 1U};
    cp_measure_clear(found.net_done, m->index->net_count);
    cp_measure_clear(found.part_done, m->index->counts.footprints);
    found.nets[0] = net;
    found.through[0] = CP_BOARD_NONE;
    found.before[0] = 0U;
    found.net_done[net] = 1U;
    return found;
}

static bool is_ground(const CpMeasure *m, const Search *search, uint32_t net)
{
    return (bool)(net == cp_measure_ground(m) || net == search->pins->ground);
}

/* Two diodes in one part, from a line to ground and to a supply. */
static bool is_clamp(const CpMeasure *m, const Search *search, Step step)
{
    const uint32_t supply = step.net;
    const CpBoardFootprint *record = &m->index->footprints[step.part];
    uint32_t line = CP_BOARD_NONE;
    bool good = cp_measure_reference_is(m, step.part, clamp_words);
    bool ground = false;
    for (uint32_t i = 0U; good && i < record->pad_count; ++i) {
        const uint32_t net = m->index->pads[record->first_pad + i].net;
        if (net == CP_BOARD_NONE || net == supply || is_ground(m, search, net)) {
            ground = (bool)(ground || (net != CP_BOARD_NONE && net != supply));
            continue;
        }
        good = (bool)(line == CP_BOARD_NONE || line == net);
        line = net;
    }
    return (bool)(good && ground);
}

/* The line goes through this net, so it is no end, also if it is a supply. */
static bool is_on_route(const CpMeasure *m, const Search *search, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i <= search->hops; ++i) {
        found = (bool)(m->index->pads[search->route->hops[i].from].net == net);
    }
    return found;
}

/* No line goes on from this net: a pulse that comes there through this part goes to ground. */
static bool is_end(CpMeasure *m, const Search *search, Step step)
{
    const uint32_t ground = cp_measure_ground(m) != CP_BOARD_NONE ? cp_measure_ground(m) : search->pins->ground;
    return (bool)(is_ground(m, search, step.net)
                  || (search->supplies && !is_on_route(m, search, step.net) && cp_measure_is_supply(m, step.net, ground)
                      && (cp_measure_reference_is(m, step.part, hold_words) || is_clamp(m, search, step))));
}

static bool can_connect(const CpMeasure *m, const Search *search, const Found *found, uint32_t part)
{
    return (bool)(part != CP_BOARD_NONE && part != search->connector && part != search->without && found->part_done[part] == 0U
                  && cp_measure_is_fitted(m, part));
}

/* Add the other nets of a part that is on the net number at. Return true if one of them is a line of the protection part. */
static bool go_through(CpMeasure *m, const Search *search, uint32_t part, Found *found, uint32_t at)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    bool line = false;
    found->part_done[part] = 1U;
    cp_measure_reads_part(m, part);
    for (uint32_t i = 0U; !line && i < record->pad_count; ++i) {
        const uint32_t net = m->index->pads[record->first_pad + i].net;
        if (net == CP_BOARD_NONE || found->net_done[net] != 0U || is_end(m, search, (Step){part, net})) {
            continue;
        }
        line = cp_protect_is_line(m, search->pins, net);
        found->net_done[net] = 1U;
        found->nets[found->count] = net;
        found->through[found->count] = part;
        found->before[found->count] = at;
        found->count++;
    }
    return line;
}

/* The parts and nets that connect to the pin without one part of the route. Return true if the protection part is one of them.
 * Its net is then the last one. */
static bool is_connected(CpMeasure *m, const Search *search, uint32_t net, Found *found)
{
    bool line = false;
    *found = start_found(m, net);
    for (uint32_t at = 0U; !line && at < found->count; ++at) {
        const CpBoardNet *record = &m->index->nets[found->nets[at]];
        cp_measure_reads_pins(m, found->nets[at]);
        for (uint32_t i = 0U; !line && i < record->pad_count; ++i) {
            const uint32_t part = m->index->pads[m->index->net_items[record->first_item + i].index].footprint;
            line = (bool)(can_connect(m, search, found, part) && go_through(m, search, part, found, at));
        }
    }
    return line;
}

/* Name the parts of the other way, from the connector on. */
static void say_way(CpMeasure *m, const Found *found)
{
    enum { NAMES = 4 };
    uint32_t parts[NAMES] = {CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE};
    size_t count = 0U;
    for (uint32_t at = found->count - 1U; found->through[at] != CP_BOARD_NONE; at = found->before[at]) {
        for (size_t i = (size_t)NAMES - 1U; i > 0U; --i) {
            parts[i] = parts[i - 1U];
        }
        parts[0] = found->through[at];
        count++;
    }
    cp_measure_say(m, "The line can also go through ");
    for (size_t i = 0U; i < count && i < (size_t)NAMES; ++i) {
        cp_measure_say(m, i == 0U ? "" : (i + 1U == count ? " and " : ", "));
        cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, parts[i]});
    }
    if (count > (size_t)NAMES) {
        cp_measure_say(m, " and other parts");
    }
    cp_measure_give_up(m, ". So it is not known which way it takes.");
}

void cp_protect_one_way(CpMeasure *m, const CpProtectPins *pins, const CpProtectRoute *route)
{
    const uint32_t hops = cp_protect_series_count(route);
    const CpBoardPad *pads = m->index->pads;
    Search search = {.pins = pins, .route = route, .hops = hops, .supplies = true};
    for (uint32_t i = 0U; i < hops; ++i) {
        search.supplies = (bool)(search.supplies
                                 && cp_measure_reference_is(m, pads[route->hops[i].to].footprint, sure_words));
    }
    for (uint32_t i = 0U; i < hops && !m->no_value; ++i) {
        Found found;
        search.connector = pads[route->hops[0].from].footprint;
        search.without = pads[route->hops[i].to].footprint;
        if (is_connected(m, &search, pads[route->hops[0].from].net, &found)) {
            say_way(m, &found);
        }
    }
}
