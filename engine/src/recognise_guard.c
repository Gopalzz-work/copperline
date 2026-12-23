#include "recognise_circuit.h"
#include "recognise_name.h"

/* Protection parts, common-mode chokes and isolation. */

enum {
    CONNECTOR_PINS = 8,
    SIDE_PADS_MIN = 4,
    SIDE_PADS_MAX = 64,
    /* The two sides of an isolation part are at least 2.5 mm apart. */
    SIDE_GAP = 2500000
};

/* 1 Mohm: a larger resistor does not connect two circuits. */
#define BRIDGE_MICRO UINT64_C(1000000000000)

/* ---- Protection -------------------------------------------------------- */

/* The names of protection parts and of the common series of such parts. */
bool cp_rc_protection_name(const CpRcCircuit *c, uint32_t part)
{
    return cp_rc_part_has(c, part,
        " TVS* ESD* VARISTOR* MOV SUPPRESSOR* SURGE* GDT SMAJ* SMBJ* SMCJ* SMDJ* P6KE* P4KE*"
        " P6SMB* PESD* USBLC* TPD* RCLAMP* PRTR* SRV05* SP05* NUP* IP42* PUSB* SM712* CDSOT* ");
}

/* Add the pins of the connectors on a net. Return their number. */
static size_t add_connectors(CpRcCircuit *c, uint32_t net, bool add)
{
    size_t count = 0U;
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads && count < (size_t)CONNECTOR_PINS; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        const CpBoardPad *item = cp_rc_pad_of(c, pad);
        if (cp_rc_class_of(c, item->footprint) != CP_RC_PART_CONNECTOR || item->number.len == 0U) {
            continue;
        }
        if (add) {
            cp_rc_draft_add(c, CP_OBL_ROLE_SERVES, cp_rc_item_pad(pad));
        }
        count++;
    }
    return count;
}

/* Get the next net of the part that is not ground, in the order of its pads. */
static uint32_t next_line(const CpRcCircuit *c, uint32_t part, uint32_t *at)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    while (*at < fp->pad_count) {
        uint32_t pad = fp->first_pad + *at;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        (*at)++;
        if (cp_rc_net_real(c, net) && cp_rc_net_class(c, net) != CP_RC_NET_GROUND
            && cp_rc_part_pad_on(c, part, net) == pad) {
            return net;
        }
    }
    return CP_BOARD_NONE;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void propose_line(CpRcCircuit *c, uint32_t part, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    cp_rc_draft_begin(c);
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        if (cp_rc_pad_of(c, fp->first_pad + i)->net == net) {
            cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(fp->first_pad + i));
        }
    }
    if (add_connectors(c, net, true) == 0U) {
        return;
    }
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
                        "The protection part is close to the connector.");
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_PATH_ORDER,
                        "The path goes from the connector through the protection part to the circuit.");
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_SIDE_BRANCH,
                        "The protection part is not on a side branch.");
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_TRACE_WIDTH,
                        "The traces of the protection part are wide enough.");
}

static void check_protection(CpRcCircuit *c, uint32_t part)
{
    CpRcItem item = cp_rc_item_part(part);
    uint32_t ground = cp_rc_ground_pad(c, part);
    uint32_t pads = cp_rc_part_of(c, part)->pad_count;
    uint32_t at = 0U;
    uint32_t line = CP_BOARD_NONE;
    uint32_t net = next_line(c, part, &at);
    for (uint32_t i = 0U; i < pads && net != CP_BOARD_NONE && line == CP_BOARD_NONE; ++i) {
        line = add_connectors(c, net, false) > 0U ? net : CP_BOARD_NONE;
        net = next_line(c, part, &at);
    }
    bool named = cp_rc_protection_name(c, part);
    bool simple = (bool)(cp_rc_class_of(c, part) == CP_RC_PART_DIODE && line != CP_BOARD_NONE
                         && cp_rc_net_class(c, line) == CP_RC_NET_SIGNAL);
    if (ground == CP_BOARD_NONE || (!named && !simple)
        || !cp_rc_match_begin(c, CP_RECOG_PROTECTION, part, line)) {
        return;
    }
    if (named) {
        cp_rc_match_fact(c, "$1 has the name of a protection part.", item, item, item);
    }
    cp_rc_match_fact(c, "$1 connects to $2.", cp_rc_item_pad(ground),
                     cp_rc_item_net(cp_rc_pad_of(c, ground)->net), item);
    if (line != CP_BOARD_NONE) {
        cp_rc_match_fact(c, "$1 goes from $2 to a connector.", cp_rc_item_net(line), item, item);
    }
    if (!named || line == CP_BOARD_NONE) {
        cp_rc_match_possible(c);
        cp_rc_match_missing(c, named ? "No net of $1 goes directly to a connector."
                                : "The name of $1 does not say that it is a protection part.", item);
        return;
    }
    at = 0U;
    net = next_line(c, part, &at);
    for (uint32_t i = 0U; i < pads && net != CP_BOARD_NONE; ++i) {
        propose_line(c, part, net);
        net = next_line(c, part, &at);
    }
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(ground));
    cp_rc_draft_add(c, CP_OBL_ROLE_REFERENCE, cp_rc_item_net(cp_rc_pad_of(c, ground)->net));
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
                        "The ground pad of the protection part is close to its via.");
}

static void check_choke(CpRcCircuit *c, uint32_t part)
{
    CpRcItem item = cp_rc_item_part(part);
    if (!cp_rc_match_begin(c, CP_RECOG_PROTECTION, part, CP_BOARD_NONE)) {
        return;
    }
    cp_rc_match_fact(c, "$1 has the name of a common-mode choke and at least four pads.", item,
                     item, item);
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, item);
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_FILTER_COUPLING,
                        "No copper beneath the choke couples its two sides.");
}

void cp_rc_find_protection(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
        CpRcPartClass type = cp_rc_class_of(c, part);
        if (type == CP_RC_PART_CHOKE) {
            check_choke(c, part);
        } else if (type == CP_RC_PART_DIODE || type == CP_RC_PART_IC
                   || type == CP_RC_PART_VARISTOR || type == CP_RC_PART_OTHER) {
            check_protection(c, part);
        }
    }
}

/* ---- Isolation --------------------------------------------------------- */

/* A part with two rows of pads that share no net. */
typedef struct {
    uint32_t part;
    bool vertical;   /* The rows are above and below each other. */
    int64_t split;   /* The coordinate between the rows. */
    uint32_t ground[2];
    uint32_t net[2]; /* The ground, or else the net with the most pads. */
    size_t pads[2];
    bool named;      /* The name or class of an isolation part. */
} Barrier;

static size_t side_of(const CpRcCircuit *c, const Barrier *b, uint32_t pad)
{
    CpBoardPoint at = cp_rc_pad_own(c, pad);
    return (b->vertical ? at.y : at.x) < b->split ? 0U : 1U;
}

/* Find the widest gap between two rows of pads. */
static bool find_split(const CpRcCircuit *c, Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    int64_t widest = 0;
    for (uint32_t i = 0U; i < fp->pad_count * 2U; ++i) {
        bool vertical = (bool)(i >= fp->pad_count);
        CpBoardPoint own = cp_rc_pad_own(c, fp->first_pad + i % fp->pad_count);
        int64_t from = vertical ? own.y : own.x;
        int64_t next = INT64_MAX;
        for (uint32_t k = 0U; k < fp->pad_count; ++k) {
            CpBoardPoint other = cp_rc_pad_own(c, fp->first_pad + k);
            int64_t at = vertical ? other.y : other.x;
            next = at > from && at < next ? at : next;
        }
        if (next != INT64_MAX && next - from > widest) {
            widest = next - from;
            b->vertical = vertical;
            b->split = from + (next - from) / 2;
        }
    }
    return (bool)(widest >= (int64_t)SIDE_GAP);
}

/* True if a pad before this one has the same net on the other side. */
static bool on_both_sides(const CpRcCircuit *c, const Barrier *b, uint32_t pad)
{
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    size_t side = side_of(c, b, pad);
    for (uint32_t k = cp_rc_part_of(c, b->part)->first_pad; k < pad; ++k) {
        if (cp_rc_pad_of(c, k)->net == net && side_of(c, b, k) != side) {
            return true;
        }
    }
    return false;
}

static bool look_at_sides(const CpRcCircuit *c, Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t pad = fp->first_pad + i;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (!cp_rc_net_real(c, net)) {
            continue;
        }
        size_t side = side_of(c, b, pad);
        if (on_both_sides(c, b, pad)) {
            return false;
        }
        b->pads[side]++;
        if (cp_rc_net_class(c, net) == CP_RC_NET_GROUND) {
            b->ground[side] = net;
        }
        if (b->net[side] == CP_BOARD_NONE
            || cp_rc_net_pads(c, net) > cp_rc_net_pads(c, b->net[side])) {
            b->net[side] = net;
        }
    }
    for (size_t side = 0U; side < 2U; ++side) {
        if (b->ground[side] != CP_BOARD_NONE) {
            b->net[side] = b->ground[side];
        }
    }
    return (bool)(b->pads[0] > 0U && b->pads[1] > 0U);
}

static bool find_barrier(const CpRcCircuit *c, uint32_t part, Barrier *b)
{
    static const Barrier empty = {0};
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    CpRcPartClass type = cp_rc_class_of(c, part);
    *b = empty;
    b->part = part;
    for (size_t side = 0U; side < 2U; ++side) {
        b->ground[side] = CP_BOARD_NONE;
        b->net[side] = CP_BOARD_NONE;
    }
    if ((type != CP_RC_PART_IC && type != CP_RC_PART_TRANSFORMER && type != CP_RC_PART_RELAY
         && type != CP_RC_PART_OTHER)
        || fp->pad_count < (uint32_t)SIDE_PADS_MIN || fp->pad_count > (uint32_t)SIDE_PADS_MAX
        || !find_split(c, b) || !look_at_sides(c, b)) {
        return false;
    }
    uint32_t anode = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_ANODE, 0U);
    uint32_t cathode = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_CATHODE, 0U);
    bool coupler = (bool)(type == CP_RC_PART_IC && anode != CP_BOARD_NONE
                          && cathode != CP_BOARD_NONE
                          && side_of(c, b, anode) == side_of(c, b, cathode));
    b->named = (bool)(coupler || type == CP_RC_PART_TRANSFORMER || type == CP_RC_PART_RELAY
                      || cp_rc_part_has(c, part, " OPTO* ISOLAT* ISO* PHOTOCOUPLER* "));
    bool grounds = (bool)(b->ground[0] != CP_BOARD_NONE && b->ground[1] != CP_BOARD_NONE);
    return (bool)(b->named || (grounds && type == CP_RC_PART_IC));
}

/* The first net of the group of a net. Each step makes the way shorter. */
static uint32_t group_of(CpRcCircuit *c, uint32_t net)
{
    uint32_t *parent = c->r->work;
    uint32_t at = net;
    for (uint32_t step = 0U; step < c->board->net_count && parent[at] != at; ++step) {
        parent[at] = parent[parent[at]];
        at = parent[at];
    }
    return at;
}

static void join(CpRcCircuit *c, uint32_t left, uint32_t right)
{
    uint32_t a = group_of(c, left);
    uint32_t b = group_of(c, right);
    if (a < b) {
        c->r->work[b] = a;
    } else {
        c->r->work[a] = b;
    }
}

/* True if current can flow from one pad of the part to another. */
static bool conducts(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    uint64_t micro = 0U;
    CpRcPartClass type = cp_rc_class_of(c, part);
    if (type == CP_RC_PART_CAPACITOR || type == CP_RC_PART_CONNECTOR) {
        return false;
    }
    return (bool)(type != CP_RC_PART_RESISTOR || !cp_rc_part_value(c, part, value)
                  || !cp_rc_value_ohms(value, &micro) || micro < BRIDGE_MICRO);
}

/* Join the nets of each part. The two sides of a barrier stay apart. */
static void join_part(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t first[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    Barrier barrier;
    if (!conducts(c, part)) {
        return;
    }
    bool split = find_barrier(c, part, &barrier);
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        if (!cp_rc_net_real(c, net)) {
            continue;
        }
        size_t side = split ? side_of(c, &barrier, fp->first_pad + i) : 0U;
        if (first[side] == CP_BOARD_NONE) {
            first[side] = net;
        } else {
            join(c, first[side], net);
        }
    }
}

/* True if no net of one side connects to the other side through other parts. */
static bool separated(CpRcCircuit *c, const Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        size_t other = 1U - side_of(c, b, fp->first_pad + i);
        if (cp_rc_net_real(c, net) && group_of(c, net) == group_of(c, b->net[other])) {
            return false;
        }
    }
    return true;
}

static void check_isolation(CpRcCircuit *c, uint32_t part)
{
    Barrier b;
    CpRcItem item = cp_rc_item_part(part);
    if (!find_barrier(c, part, &b)) {
        return;
    }
    bool apart = separated(c, &b);
    if ((!apart && !b.named) || !cp_rc_match_begin(c, CP_RECOG_ISOLATION, part, CP_BOARD_NONE)) {
        return;
    }
    if (b.named) {
        cp_rc_match_fact(c, "$1 has the name or the pins of an isolation part.", item, item, item);
    }
    cp_rc_match_fact(c, "Its pads are in two rows without a common net: $1 and $2.",
                     cp_rc_item_net(b.net[0]), cp_rc_item_net(b.net[1]), item);
    if (!apart) {
        cp_rc_match_possible(c);
        cp_rc_match_missing(c, "Other parts connect the two sides of $1.", item);
        return;
    }
    cp_rc_match_fact(c, "No other part connects the two sides.", item, item, item);
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, item);
    cp_rc_draft_add(c, CP_OBL_ROLE_REFERENCE, cp_rc_item_net(b.net[0]));
    cp_rc_draft_add(c, CP_OBL_ROLE_REFERENCE, cp_rc_item_net(b.net[1]));
    cp_rc_draft_propose(c, CP_OBL_ISOLATION_CLEARANCE, "The two sides are far apart through air.");
    cp_rc_draft_propose(c, CP_OBL_ISOLATION_CREEPAGE, "The two sides are far apart along the surface.");
    cp_rc_draft_propose(c, CP_OBL_ISOLATION_BRIDGES, "No copper is between the two sides on any layer.");
}

void cp_rc_find_isolation(CpRcCircuit *c)
{
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        c->r->work[net] = net;
    }
    for (uint32_t part = 0U; part < c->board->counts.footprints; ++part) {
        join_part(c, part);
    }
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
        check_isolation(c, part);
    }
}
