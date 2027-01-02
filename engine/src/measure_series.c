#include "measure_current.h"
#include "board_index.h"
#include "recognise_name.h"

/* A part in series that is not fitted, between two named ends of a current.
 *
 * The rules for a current measure each net that the obligation names. A part such as a fuse connects two of these nets.
 * If it is not fitted, each net can still have copper between other pads, but no current goes from one named
 * end to the other one. Then the values are not those of the current, so the check is incomplete.
 *
 * The search goes from net to net through the fitted parts. A capacitor carries no such current. A net between
 * two parts that the obligation does not name counts only if its parts have at most two nets, as in a chain of
 * resistors, and if its name is not that of a ground. So the search does not go through a ground net or through the supply
 * of a chip. It also does not go through the parts at the ends of the current. */

enum {
    PATH = (1 << CP_OBL_ROLE_SUBJECT) | (1 << CP_OBL_ROLE_SERVES),
    SIDE_NETS = 96, /* More than all nets that an obligation can name. */
    PART_NETS = 8
};

/* The nets that a current can reach. */
typedef struct {
    uint32_t nets[SIDE_NETS];
    uint32_t count;
    bool full; /* A net had no space. */
} Side;

/* With all, the parts that are not fitted also count. No current goes through the part skip. */
typedef struct {
    uint32_t start;
    uint32_t skip;
    bool all;
} From;

static bool has_net(const Side *side, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < side->count; ++i) {
        found = (bool)(side->nets[i] == net);
    }
    return found;
}

static void add_net(Side *side, uint32_t net)
{
    const bool space = (bool)(side->count < (uint32_t)SIDE_NETS);
    if (has_net(side, net)) {
        return;
    }
    side->full = (bool)(side->full || !space);
    if (space) {
        side->nets[side->count] = net;
        side->count++;
    }
}

/* The obligation names the net or a pin on it. */
static bool is_named(const CpMeasure *m, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; !found && cp_measure_object_next(m, (unsigned)PATH, &i); ++i) {
        found = (bool)(m->objects[i].net == net);
    }
    return found;
}

static bool has_two_nets(const CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    uint32_t nets[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    bool good = true;
    for (uint32_t i = 0U; good && i < record->pad_count; ++i) {
        const uint32_t net = m->index->pads[record->first_pad + i].net;
        if (net == CP_BOARD_NONE || net == nets[0] || net == nets[1]) {
            continue;
        }
        good = (bool)(nets[1] == CP_BOARD_NONE);
        nets[nets[0] == CP_BOARD_NONE ? 0 : 1] = net;
    }
    return good;
}

/* The obligation does not have to name the ground net. A return line is a ground here too: no current goes on through it. */
static bool has_ground_name(const CpMeasure *m, uint32_t net)
{
    enum { NAME_CAP = 256 }; /* A longer name is that of a signal in a deep sheet. */
    char name[NAME_CAP];
    char last[NAME_CAP];
    if (!cp_board_text_copy(m->index, m->index->nets[net].name, name, sizeof name)) {
        return false;
    }
    return (bool)(cp_rc_name_ground(name)
                  || (cp_rc_name_net(last, sizeof last, name) && cp_rc_name_has(last, " COM COMMON RTN RETURN ")));
}

/* The net is between parts with two nets, as in a chain. This is the same for all obligations, so the board keeps it. */
static bool is_chain(CpMeasure *m, uint32_t net)
{
    enum { UNKNOWN = 0, YES = 1, NOT = 2 };
    CpMeasureChains *kept = &m->chains;
    if (kept->round != m->history.round) {
        cp_measure_zero(kept->nets, sizeof kept->nets);
        kept->round = m->history.round;
    }
    if (kept->nets[net] == (uint8_t)UNKNOWN) {
        const CpBoardNet *record = &m->index->nets[net];
        bool good = (bool)!has_ground_name(m, net);
        for (uint32_t i = 0U; good && i < record->pad_count; ++i) {
            const uint32_t pad = m->index->net_items[record->first_item + i].index;
            good = has_two_nets(m, m->index->pads[pad].footprint);
        }
        kept->nets[net] = good ? (uint8_t)YES : (uint8_t)NOT;
    }
    return (bool)(kept->nets[net] == (uint8_t)YES);
}

static bool can_pass(CpMeasure *m, uint32_t net)
{
    return (bool)(net != CP_BOARD_NONE && net != cp_measure_ground(m) && (is_named(m, net) || is_chain(m, net)));
}

/* Add the other nets of a part. */
static void add_part(CpMeasure *m, uint32_t part, Side *side)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t net = m->index->pads[record->first_pad + i].net;
        if (net != CP_BOARD_NONE && !has_net(side, net) && can_pass(m, net)) {
            add_net(side, net);
        }
    }
}

/* The part has a named end of the current, and a net that the obligation does not name. The current ends there: the part
 * is a connector or a load, and its other net is often the ground. */
static bool is_end(const CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    bool end = false;
    bool other = false;
    for (uint32_t i = 0U; !end && cp_measure_object_next(m, (unsigned)PATH, &i); ++i) {
        end = (bool)(m->objects[i].part == part);
    }
    for (uint32_t i = 0U; end && !other && i < record->pad_count; ++i) {
        const uint32_t net = m->index->pads[record->first_pad + i].net;
        other = (bool)(net != CP_BOARD_NONE && !is_named(m, net));
    }
    return other;
}

/* Add the nets behind each part of a net. */
static void add_behind(CpMeasure *m, const From *from, uint32_t net, Side *side)
{
    const CpBoardNet *record = &m->index->nets[net];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        const uint32_t part = m->index->pads[pad].footprint;
        if (part != from->skip && (from->all || cp_measure_is_fitted(m, part))
            && !cp_measure_reference_is(m, part, "C,") && !is_end(m, part)) {
            add_part(m, part, side);
        }
    }
}

static void reach(CpMeasure *m, const From *from, Side *side)
{
    side->count = 0U;
    side->full = false;
    add_net(side, from->start);
    for (uint32_t at = 0U; at < side->count; ++at) {
        add_behind(m, from, side->nets[at], side);
    }
}

/* The first named end on one of these nets that is not on a net of the other side, or CP_BOARD_NONE. */
static uint32_t end_of(const CpMeasure *m, const Side *side, const Side *other)
{
    uint32_t end = CP_BOARD_NONE;
    for (uint32_t i = 0U; end == CP_BOARD_NONE && cp_measure_object_next(m, (unsigned)PATH, &i); ++i) {
        const CpOblObjectKind kind = m->objects[i].object->kind;
        for (uint32_t pad = 0U; end == CP_BOARD_NONE
             && (kind == CP_OBL_OBJECT_PIN || kind == CP_OBL_OBJECT_PART)
             && cp_measure_pad_next(m, &m->objects[i], &pad); ++pad) {
            const uint32_t net = m->index->pads[pad].net;
            end = has_net(side, net) && !has_net(other, net) ? pad : end;
        }
    }
    return end;
}

/* No named end is behind a net of the part, also with the other parts that are not fitted. Most such nets are short, for
 * example that between a resistor and an LED. */
static bool is_dead_end(CpMeasure *m, uint32_t part, uint32_t net)
{
    static const Side none = {.count = 0U};
    const From from = {net, part, true};
    Side side;
    if (is_named(m, net)) {
        return false;
    }
    reach(m, &from, &side);
    return (bool)(!side.full && end_of(m, &side, &none) == CP_BOARD_NONE);
}

/* Say it if no fitted part connects these two nets of a part, and if a named end is on each side. */
static bool is_open(CpMeasure *m, uint32_t part, const uint32_t nets[2])
{
    static const Side none = {.count = 0U};
    Side one;
    Side two;
    const From first = {nets[0], CP_BOARD_NONE, false};
    const From second = {nets[1], part, true};
    if (is_dead_end(m, part, nets[0]) || is_dead_end(m, part, nets[1])) {
        return false;
    }
    reach(m, &first, &one);
    if (has_net(&one, nets[1])) {
        return false;
    }
    reach(m, &second, &two);
    if (one.full || two.full) {
        cp_measure_skipped(m, 1U);
        cp_measure_incomplete(m, "The current goes through too many nets to find each part that is not fitted.");
        return true;
    }
    const uint32_t from = end_of(m, &one, &none);
    const uint32_t to = end_of(m, &two, &one);
    if (from == CP_BOARD_NONE || to == CP_BOARD_NONE) {
        return false;
    }
    cp_measure_skipped(m, 1U);
    cp_measure_incomplete(m, "");
    cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, part});
    cp_measure_say(m, " is marked as not fitted, so no path connects ");
    cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_PAD, from});
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_PAD, to});
    cp_measure_say(m, ".");
    return true;
}

/* A part with many nets has too many pairs, so only its first nets count. */
static void check_part(CpMeasure *m, uint32_t part)
{
    Side own = {.count = 0U};
    bool open = false;
    add_part(m, part, &own);
    own.count = own.count > (uint32_t)PART_NETS ? (uint32_t)PART_NETS : own.count;
    for (uint32_t i = 0U; !open && i < own.count; ++i) {
        for (uint32_t k = i + 1U; !open && k < own.count; ++k) {
            const uint32_t nets[2] = {own.nets[i], own.nets[k]};
            open = is_open(m, part, nets);
        }
    }
}

/* No current goes through a capacitor, so it cannot open a way. */
static bool can_open(const CpMeasure *m, uint32_t part)
{
    return (bool)(!cp_measure_is_fitted(m, part) && !cp_measure_reference_is(m, part, "C,"));
}

/* The answer for a current names no other parts if all are fitted. So with the first part that is not fitted, each answer
 * before this round is old. */
void cp_measure_read_unfitted(CpMeasure *m)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->index->counts.footprints; ++i) {
        found = can_open(m, i);
    }
    m->history.start = found && !m->chains.unfitted ? m->history.round : m->history.start;
    m->chains.unfitted = found;
}

void cp_measure_series(CpMeasure *m)
{
    for (uint32_t i = 0U; i < m->index->counts.footprints; ++i) {
        if (can_open(m, i)) {
            cp_measure_reads(m, (unsigned)CP_MEASURE_READ_PARTS);
            check_part(m, i);
        }
    }
}
