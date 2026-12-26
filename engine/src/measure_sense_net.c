#include "measure_sense_way.h"

/* The nets of a sense line: from the pin that measures, through resistors in series, to the pad
 * of the sense resistor. */

enum {
    WALK_NETS = 32,
    /* A net with more pads is a supply or a ground, and not a part of a sense line. */
    WALK_PADS = 16
};

/* A net that the search found: from is the pad where the line comes, and back is the place of
 * the net before it. to is the pad of the resistor on that net. */
typedef struct {
    uint32_t net;
    uint32_t from;
    uint32_t to;
    uint32_t back;
    uint32_t depth;
} Visit;

typedef struct {
    Visit visits[WALK_NETS];
    uint32_t count;
} Walk;

/* The pad belongs to a pin or part with this role. */
static bool is_pad_of(const CpMeasure *m, CpBoardRef pad, unsigned role)
{
    const uint32_t part = m->index->pads[pad.index].footprint;
    bool found = false;
    for (uint32_t i = 0U; !found && cp_measure_object_next(m, 1U << role, &i); ++i) {
        uint32_t own = pad.index;
        found = (bool)(m->objects[i].part == part
                       && cp_measure_pad_next(m, &m->objects[i], &own) && own == pad.index);
    }
    return found;
}

/* A pin or part with this role has a pad on the net. */
static bool has_role(const CpMeasure *m, const CpBoardNet *net, unsigned role)
{
    for (uint32_t i = 0U; i < net->pad_count; ++i) {
        if (is_pad_of(m, m->index->net_items[net->first_item + i], role)) {
            return true;
        }
    }
    return false;
}

static void visit(const CpMeasure *m, Walk *walk, const Visit *next)
{
    bool known = (bool)(next->net >= m->index->net_count
                        || next->depth >= (uint32_t)CP_MEASURE_SENSE_NETS
                        || walk->count >= (uint32_t)WALK_NETS);
    for (uint32_t i = 0U; i < walk->count; ++i) {
        known = (bool)(known || walk->visits[i].net == next->net);
    }
    if (!known) {
        walk->visits[walk->count] = *next;
        walk->count++;
    }
}

/* The pad on the other side of a resistor with two pads, or CP_BOARD_NONE. The sense resistor
 * itself is not a part of a line, and no signal goes through a resistor that is not fitted. */
static uint32_t across(CpMeasure *m, uint32_t pad)
{
    const uint32_t part = m->index->pads[pad].footprint;
    if (part >= m->index->counts.footprints || m->index->footprints[part].pad_count != 2U
        || cp_measure_is_subject_part(m, part)) {
        return CP_BOARD_NONE;
    }
    const CpBoardFootprint *resistor = &m->index->footprints[part];
    cp_measure_reads_part(m, part);
    return cp_measure_reference_is(m, part, "R,") && cp_measure_is_fitted(m, part)
        ? resistor->first_pad + (pad == resistor->first_pad ? 1U : 0U) : CP_BOARD_NONE;
}

/* Go from the net to all others with one resistor. */
static void go_on(CpMeasure *m, Walk *walk, uint32_t at)
{
    const Visit from = walk->visits[at];
    const CpBoardNet *record = &m->index->nets[from.net];
    if (record->pad_count > (uint32_t)WALK_PADS) {
        return;
    }
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        const uint32_t other = across(m, pad);
        if (other != CP_BOARD_NONE) {
            const Visit next = {m->index->pads[other].net, other, pad, at, from.depth + 1U};
            visit(m, walk, &next);
        }
    }
}

/* The nearest net with a pin or part of this role, or CP_BOARD_NONE. The search does not go
 * through a net of a subject, because the current goes through this net. */
static uint32_t walk_to(CpMeasure *m, Walk *walk, const Visit *start, CpOblRole role)
{
    walk->count = 0U;
    visit(m, walk, start);
    for (uint32_t i = 0U; i < walk->count; ++i) {
        const CpBoardNet *net = &m->index->nets[walk->visits[i].net];
        const bool subject = has_role(m, net, (unsigned)CP_OBL_ROLE_SUBJECT);
        cp_measure_reads_net(m, walk->visits[i].net);
        if (role == CP_OBL_ROLE_SUBJECT ? subject
                                        : (!subject && has_role(m, net, (unsigned)role))) {
            return i;
        }
        if (!subject) {
            go_on(m, walk, i);
        }
    }
    return CP_BOARD_NONE;
}

bool cp_measure_sense_nets(CpMeasure *m, const CpMeasureObject *pin, CpMeasureSenseNets *nets)
{
    const Visit start = {pin->net, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, 0U};
    Walk walk;
    uint32_t to = CP_BOARD_NONE;
    uint32_t at = walk_to(m, &walk, &start, CP_OBL_ROLE_SUBJECT);
    nets->count = at == CP_BOARD_NONE ? 0U : walk.visits[at].depth + 1U;
    for (uint32_t i = nets->count; i > 0U; --i) {
        const Visit *step = &walk.visits[at];
        nets->nets[i - 1U] = step->net;
        nets->from[i - 1U] = step->from;
        nets->to[i - 1U] = to;
        to = step->to;
        at = step->back;
    }
    return (bool)(nets->count > 0U);
}

bool cp_measure_sense_allows(CpMeasure *m, uint32_t pad)
{
    Walk walk;
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    cp_measure_reads_part(m, m->index->pads[pad].footprint);
    if (is_pad_of(m, ref, (unsigned)CP_OBL_ROLE_SERVES) || !cp_measure_is_pin(m, pad)) {
        return true; /* No current goes into a pad without a part. */
    }
    const uint32_t other = across(m, pad);
    if (other == CP_BOARD_NONE) {
        return false;
    }
    const Visit start = {m->index->pads[other].net, other, pad, CP_BOARD_NONE, 0U};
    return (bool)(walk_to(m, &walk, &start, CP_OBL_ROLE_SERVES) != CP_BOARD_NONE);
}
