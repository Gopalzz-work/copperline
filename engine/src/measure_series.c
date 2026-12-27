#include "measure_current.h"

/* A part in series that is not fitted, between two named ends of a current.
 *
 * The rules for a current measure each net that the obligation names. A part such as a fuse connects two of these nets.
 * If it is not fitted, each net can still have copper between other pads, but no current goes from one named
 * end to the other one. Then the values are not those of the current, so the check is incomplete.
 *
 * The search goes from net to net through the fitted parts. A capacitor carries no such current. A net between
 * two parts that the obligation does not name counts only if its parts have at most two nets, as in a chain of
 * resistors. So the search does not go through the ground net or through the supply of a chip. It also does not go
 * through the parts at the ends of the current. */

enum {
    PATH = (1 << CP_OBL_ROLE_SUBJECT) | (1 << CP_OBL_ROLE_SERVES),
    SIDE_NETS = 96, /* More than all nets that an obligation can name. */
    PART_NETS = 8
};

/* The nets that a current can reach. */
typedef struct {
    uint32_t nets[SIDE_NETS];
    uint32_t count;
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
    if (side->count < (uint32_t)SIDE_NETS && !has_net(side, net)) {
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

static bool can_pass(const CpMeasure *m, uint32_t net)
{
    if (net == CP_BOARD_NONE || net == cp_measure_ground(m)) {
        return false;
    }
    const CpBoardNet *record = &m->index->nets[net];
    bool good = true;
    if (is_named(m, net)) {
        return true;
    }
    for (uint32_t i = 0U; good && i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        good = has_two_nets(m, m->index->pads[pad].footprint);
    }
    return good;
}

/* Add the other nets of a part. */
static void add_part(const CpMeasure *m, uint32_t part, Side *side)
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
static void add_behind(const CpMeasure *m, const From *from, uint32_t net, Side *side)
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

static void reach(const CpMeasure *m, const From *from, Side *side)
{
    side->count = 0U;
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

/* Say it if no fitted part connects these two nets of a part, and if a named end is on each side. */
static bool is_open(CpMeasure *m, uint32_t part, const uint32_t nets[2])
{
    static const Side none = {.count = 0U};
    Side one;
    Side two;
    const From first = {nets[0], CP_BOARD_NONE, false};
    const From second = {nets[1], part, true};
    reach(m, &first, &one);
    if (has_net(&one, nets[1])) {
        return false;
    }
    reach(m, &second, &two);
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
            cp_measure_reads(m, (unsigned)CP_MEASURE_READ_PARTS);
            open = is_open(m, part, nets);
        }
    }
}

void cp_measure_series(CpMeasure *m)
{
    for (uint32_t i = 0U; i < m->index->counts.footprints; ++i) {
        if (!cp_measure_is_fitted(m, i) && !cp_measure_reference_is(m, i, "C,")) {
            check_part(m, i);
        }
    }
}
