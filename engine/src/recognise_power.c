#include "recognise_circuit.h"
#include "recognise_name.h"
#include "text.h"

#include <string.h>

/* Converters, gate drivers, sense resistors, thermal pads and decoupling. */

enum {
    SWITCH_PARTS = 32,
    MIN_PADS_BESIDE = 2,
    AREA_FACTOR = 4,
    TAB_FACTOR = 2,
    MAX_PADS_SORT = 4096,
    GATES_COMPARED = 16, /* On one gate net, for a pair of switches. */
    LINE_PADS = 256,     /* On one net of a rectifier or transistor. The match is only possible if a net has more. */
    SUPPLY_GROUNDS = 8   /* Grounds of one IC with a capacitor from one supply net. */
};

/* ---- Converters -------------------------------------------------------- */

/* The parts on one side of an inductor. */
typedef struct {
    uint32_t inductor;
    uint32_t sw;     /* The switch net. */
    uint32_t far;    /* The net at the other end of the inductor. */
    uint32_t out;    /* The output: far, or the net behind a sense resistor. */
    uint32_t series; /* This sense resistor. */
    uint32_t chip;   /* An IC on the switch net. */
    uint32_t pin;    /* Its pin with the name of a switch node. */
    uint32_t loose;  /* A pin of an IC without any name. */
    uint32_t control; /* The switch pin of the IC with the feedback pin. */
    uint32_t output; /* A pin of an IC that switches if a diode is there. */
    uint32_t other;  /* A pin of an IC with a name that no rule knows. */
    uint32_t parts[SWITCH_PARTS]; /* Transistors and diodes. */
    size_t part_count;
    size_t transistors;
    size_t diodes;
    bool to_ground;  /* A transistor or diode goes to ground. */
    bool low_side;   /* A transistor goes to ground. */
    bool crowded;    /* More transistors and diodes than SWITCH_PARTS. */
    uint32_t rail;   /* The other net that a transistor or diode goes to. */
    uint32_t second; /* Another such net, for a converter with two outputs. */
    bool more_rails; /* A third one. */
    uint32_t hot;    /* The supply side of the loop with the switched current. */
    uint32_t shunt;  /* A sense resistor between a transistor and ground. */
    uint32_t foot;   /* The net between them. */
    uint32_t top;    /* A sense resistor between a transistor and the supply. */
    uint32_t head;   /* The net between them. */
    uint32_t many;   /* A part whose names do not show which pins belong together. */
    uint32_t vague;  /* All such parts: one bit for each place in the list. */
    bool open;       /* A transistor goes to a net that no rule knows. */
    uint32_t odd;    /* A part whose direction or other end does not fit. */
    bool named;      /* It goes to a net with the name of a supply, without a capacitor. */
    bool unclear;    /* A step-up or a step-down converter: the names do not say. */
    char channel;    /* The channel of the switch pin, or 0. */
    uint32_t crowded_net;  /* A net or a part with more pads than the rules examine. */
    uint32_t crowded_part;
} SwitchNode;

static const uint32_t drive_pins = (uint32_t)CP_RC_PIN_DRIVE | (uint32_t)CP_RC_PIN_DRIVE_WEAK;

static const uint32_t diode_ends = (uint32_t)CP_RC_PIN_ANODE | (uint32_t)CP_RC_PIN_CATHODE;

static const SwitchNode empty_node = {
    .inductor = CP_BOARD_NONE, .sw = CP_BOARD_NONE, .out = CP_BOARD_NONE, .far = CP_BOARD_NONE,
    .series = CP_BOARD_NONE, .chip = CP_BOARD_NONE, .pin = CP_BOARD_NONE, .loose = CP_BOARD_NONE,
    .control = CP_BOARD_NONE, .second = CP_BOARD_NONE, .output = CP_BOARD_NONE, .other = CP_BOARD_NONE, .rail = CP_BOARD_NONE, .hot = CP_BOARD_NONE,
    .shunt = CP_BOARD_NONE, .foot = CP_BOARD_NONE, .top = CP_BOARD_NONE, .head = CP_BOARD_NONE, .many = CP_BOARD_NONE,
    .odd = CP_BOARD_NONE, .crowded_net = CP_BOARD_NONE, .crowded_part = CP_BOARD_NONE
};

/* The transistor of a converter, in an IC or not: a source, drain, emitter or collector. */
static const uint32_t weak_switch = (uint32_t)CP_RC_PIN_SOURCE | (uint32_t)CP_RC_PIN_DRAIN
    | (uint32_t)CP_RC_PIN_SWITCH_WEAK;

static void nothing_crowded(CpRcCircuit *c)
{
    c->r->crowded_net = CP_BOARD_NONE;
    c->r->crowded_part = CP_BOARD_NONE;
}

/* The number of pads of a net that the rules examine: 0 if the net has too many. This is then
 * recorded, and the match is only possible. */
static uint32_t few_pads(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = net == CP_BOARD_NONE ? 0U : cp_rc_net_pads(c, net);
    if (pads > (uint32_t)LINE_PADS) {
        c->r->crowded_net = net;
        pads = 0U;
    }
    return pads;
}

/* Find a sense resistor from the net to ground. */
static uint32_t ground_shunt(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = net != CP_BOARD_NONE && (c->r->chips[net] & CP_RC_SHUNT) != 0U ? cp_rc_net_pads(c, net) : 0U;
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR && cp_rc_low_value(c, part)
            && cp_rc_net_class(c, cp_rc_part_across(c, part, net)) == CP_RC_NET_GROUND) {
            return part;
        }
    }
    return CP_BOARD_NONE;
}

/* Find a sense resistor from the net to a net with a capacitor to ground. */
static uint32_t supply_shunt(const CpRcCircuit *c, uint32_t net, uint32_t *supply)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        uint32_t other = cp_rc_part_across(c, part, net);
        if (other != CP_BOARD_NONE && cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR
            && cp_rc_net_capacitors(c, other) > 0U && cp_rc_low_value(c, part)) {
            *supply = other;
            return part;
        }
    }
    return CP_BOARD_NONE;
}

/* Keep a net with a capacitor that a transistor or diode goes to. */
static void add_rail(SwitchNode *node, uint32_t net)
{
    if (node->rail == CP_BOARD_NONE || node->rail == net) {
        node->rail = net;
    } else if (node->second == CP_BOARD_NONE || node->second == net) {
        node->second = net;
    } else {
        node->more_rails = true;
    }
}

/* Another net of a transistor or diode on the switch net. Return true if it
 * goes to ground, also through a shunt. */
static bool add_far_net(const CpRcCircuit *c, SwitchNode *node, uint32_t pad)
{
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    uint32_t supply = CP_BOARD_NONE;
    if (cp_rc_net_class(c, net) == CP_RC_NET_GROUND) {
        return true;
    }
    /* A shunt to ground can have a capacitor beside it. */
    if (cp_rc_net_capacitors(c, net) > 0U && ground_shunt(c, net) == CP_BOARD_NONE) {
        add_rail(node, net);
        return false;
    }
    if (node->top != CP_BOARD_NONE && net == node->head) {
        return false;
    }
    uint32_t top = node->rail == CP_BOARD_NONE ? supply_shunt(c, net, &supply) : CP_BOARD_NONE;
    if (top != CP_BOARD_NONE) {
        node->top = top;
        node->head = net;
        node->rail = supply;
        return false;
    }
    if (node->shunt == CP_BOARD_NONE) {
        node->shunt = ground_shunt(c, net);
        node->foot = net;
    }
    bool foot = (bool)(node->shunt != CP_BOARD_NONE && node->foot == net);
    node->odd = foot ? node->odd : cp_rc_pad_of(c, pad)->footprint;
    node->open = (bool)(node->open
                        || (!foot && (cp_rc_pad_bits(c, pad) & weak_switch) != 0U));
    node->named = (bool)(node->named || cp_rc_net_class(c, net) == CP_RC_NET_SUPPLY);
    return foot;
}

static bool is_gate(const CpRcCircuit *c, uint32_t pad)
{
    return (bool)((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GATE) != 0U);
}

/* The transistors of a package with a source or a drain on the net. known receives false
 * if a pin there does not show its transistor. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static CpRecogRoles roles_on(const CpRcCircuit *c, uint32_t part, uint32_t net, bool *known)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    CpRecogRoles all = {0U, 0U, 0U, 0U, 0U, 0U};
    *known = true;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if (cp_rc_pad_of(c, pad)->net == net && cp_rc_carries_current(c, pad)) {
            CpRecogRoles own = cp_rc_roles_of(c, pad);
            bool diode = (bool)(c->r->parts[part].named && (cp_rc_pad_bits(c, pad) & diode_ends) != 0U);
            *known = (bool)(*known && (diode || cp_rc_roles_known(own)));
            all.source |= own.source;
            all.drain |= own.drain;
        }
    }
    return all;
}

/* The first gate pin, from the pad first, of a transistor with its source or drain on the
 * net. If the names do not show the transistor, each gate of the part counts. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t gate_at(const CpRcCircuit *c, uint32_t part, uint32_t net, uint32_t first)
{
    if (cp_rc_class_of(c, part) != CP_RC_PART_TRANSISTOR) {
        return CP_BOARD_NONE;
    }
    uint32_t gate = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, first);
    if (gate == CP_BOARD_NONE || !c->r->parts[part].several) {
        return gate;
    }
    bool known = false;
    CpRecogRoles there = roles_on(c, part, net, &known);
    uint32_t pads = cp_rc_part_of(c, part)->pad_count;
    for (uint32_t step = 0U; step < pads && known && gate != CP_BOARD_NONE; ++step) {
        if ((c->r->roles[gate].gate & (unsigned char)(there.source | there.drain)) != 0U) {
            return gate;
        }
        gate = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, gate + 1U);
    }
    return gate;
}

/* True if the pins with one of the bits are on more than one net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool several_nets(const CpRcCircuit *c, uint32_t part, uint32_t bits)
{
    uint32_t first = cp_rc_part_pin(c, part, bits, 0U);
    uint32_t pad = first;
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (uint32_t step = 0U; step < fp->pad_count && pad != CP_BOARD_NONE; ++step) {
        if (cp_rc_pad_of(c, pad)->net != cp_rc_pad_of(c, first)->net) {
            return true;
        }
        pad = cp_rc_part_pin(c, part, bits, pad + 1U);
    }
    return false;
}

/* What the diodes of the package do between the switch net and a pad on another net.
 * FORWARD: the current goes away from the switch net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static CpRcDiodeWay way_from(const CpRcCircuit *c, uint32_t sw, uint32_t pad)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, pad)->footprint);
    CpRcDiodeWay found = CP_RC_DIODE_NONE;
    for (uint32_t i = fp->first_pad; i < fp->first_pad + fp->pad_count; ++i) {
        CpRcDiodeWay way = cp_rc_pad_of(c, i)->net == sw ? cp_rc_diode_way(c, i, pad) : CP_RC_DIODE_NONE;
        if (way == CP_RC_DIODE_UNKNOWN || (found != CP_RC_DIODE_NONE && way != CP_RC_DIODE_NONE && way != found)) {
            return CP_RC_DIODE_UNKNOWN;
        }
        found = way == CP_RC_DIODE_NONE ? found : way;
    }
    return found;
}

/* Add the other end of a diode at the switch net. A diode takes the current from ground, or
 * it gives it to a supply. The output of an inverting converter is at the other end of the
 * diode, so its diode has the other direction. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void add_diode_end(const CpRcCircuit *c, SwitchNode *node, uint32_t pad, CpRcDiodeWay way)
{
    bool ground = add_far_net(c, node, pad);
    bool inverting = (bool)(cp_rc_net_class(c, node->out) == CP_RC_NET_GROUND);
    bool fits = way == CP_RC_DIODE_FORWARD ? (bool)(!ground && !inverting) : (bool)(ground || inverting);
    node->to_ground = (bool)(node->to_ground || ground);
    node->odd = fits ? node->odd : cp_rc_pad_of(c, pad)->footprint;
}

/* What a pin of a transistor package on another net is for the switch node. */
typedef enum {
    PIN_OTHER = 0,  /* Another transistor, or no current. */
    PIN_SWITCH = 1, /* The other end of a transistor on the node. */
    PIN_DIODE = 2,  /* The other end of a diode in the package. */
    PIN_UNKNOWN = 3
} FarPin;

/* True if a diode of the package goes from the switch net to the pad. The other pins of a
 * transistor package have no diode. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool diode_at(const CpRcCircuit *c, uint32_t sw, uint32_t pad)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, pad)->footprint);
    for (uint32_t i = fp->first_pad; i < fp->first_pad + fp->pad_count; ++i) {
        CpRcDiodeWay way = cp_rc_pad_of(c, i)->net == sw ? cp_rc_diode_way(c, i, pad) : CP_RC_DIODE_NONE;
        if (way == CP_RC_DIODE_FORWARD || way == CP_RC_DIODE_BACK) {
            return true;
        }
    }
    return false;
}

/* True if the current of this diode goes away from the switch net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool diode_leaves(const CpRcCircuit *c, uint32_t sw, uint32_t pad)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, pad)->footprint);
    for (uint32_t i = fp->first_pad; i < fp->first_pad + fp->pad_count; ++i) {
        if (cp_rc_pad_of(c, i)->net == sw && cp_rc_diode_way(c, i, pad) == CP_RC_DIODE_FORWARD) {
            return true;
        }
    }
    return false;
}

/* Look at a pin of a transistor package. there: the transistors on the switch node. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static FarPin far_pin(const CpRcCircuit *c, uint32_t sw, uint32_t pad, CpRecogRoles there)
{
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    uint32_t bits = cp_rc_pad_bits(c, pad);
    CpRecogRoles own = cp_rc_roles_of(c, pad);
    if (cp_rc_roles_known(own) && cp_rc_roles_known(there)) {
        return cp_rc_roles_joined(own, there) ? PIN_SWITCH : PIN_OTHER;
    }
    if (c->r->parts[part].named && (bits & diode_ends) != 0U) {
        return (c->r->roles[pad].anode | c->r->roles[pad].cathode) == 0U ? PIN_UNKNOWN
            : (diode_at(c, sw, pad) ? PIN_DIODE : PIN_OTHER);
    }
    return PIN_UNKNOWN;
}

/* Keep the net of the first pad with this role. Return true for another net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool other_end(const CpRcCircuit *c, uint32_t pad, unsigned role, uint32_t *net)
{
    uint32_t own = cp_rc_pad_of(c, pad)->net;
    if (role == 0U || !cp_rc_net_real(c, own)) {
        return false;
    }
    bool other = (bool)(*net != CP_BOARD_NONE && *net != own);
    *net = own;
    return other;
}

/* True if the drain pins of one of these transistors are on two nets. The package joins
 * them, so such a board is not complete. The source pins of a package with one transistor
 * can be on two nets, if no name shows the pin for the driver: one of them is this pin. */
static bool has_split(const CpRcCircuit *c, uint32_t part, CpRecogRoles there)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    const bool sources = (bool)(c->r->parts[part].several
                                || cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_DRIVER_SOURCE, 0U) != CP_BOARD_NONE);
    const unsigned char all = (unsigned char)(there.source | there.drain);
    bool split = false;
    /* One pass for each transistor, so the time is proportional to the number of pads. */
    for (unsigned bit = 1U; bit < 256U && !split; bit <<= 1U) {
        uint32_t source = CP_BOARD_NONE;
        uint32_t drain = CP_BOARD_NONE;
        for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count && (all & bit) != 0U; ++pad) {
            split = (bool)(split || other_end(c, pad, c->r->roles[pad].drain & bit, &drain)
                           || (sources && other_end(c, pad, c->r->roles[pad].source & bit, &source)));
        }
    }
    return split;
}

/* Add the other ends of the transistors of a package that are on the switch node. Return
 * true if the names do not show them. */
static bool add_transistor(const CpRcCircuit *c, SwitchNode *node, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    bool known = false;
    CpRecogRoles there = roles_on(c, part, node->sw, &known);
    bool unclear = (bool)(!known || has_split(c, part, there));
    node->transistors++;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (net == node->sw || !cp_rc_carries_current(c, pad) || !cp_rc_net_real(c, net)) {
            continue;
        }
        FarPin far = far_pin(c, node->sw, pad, there);
        if (far == PIN_DIODE) {
            add_diode_end(c, node, pad, diode_leaves(c, node->sw, pad) ? CP_RC_DIODE_FORWARD : CP_RC_DIODE_BACK);
            node->diodes++;
            continue;
        }
        bool ground = (bool)(far != PIN_OTHER && add_far_net(c, node, pad));
        unclear = (bool)(unclear || far == PIN_UNKNOWN);
        node->to_ground = (bool)(node->to_ground || ground);
        node->low_side = (bool)(node->low_side || ground);
    }
    return unclear;
}

/* The same for a diode, which can be one of several in its package. */
static bool add_diode(const CpRcCircuit *c, SwitchNode *node, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    bool unknown = false;
    node->diodes++;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (net == node->sw || !cp_rc_net_real(c, net)) {
            continue;
        }
        CpRcDiodeWay way = way_from(c, node->sw, pad);
        unknown = (bool)(unknown || way == CP_RC_DIODE_UNKNOWN);
        if (way == CP_RC_DIODE_UNKNOWN) {
            node->to_ground = (bool)(add_far_net(c, node, pad) || node->to_ground);
        } else if (way != CP_RC_DIODE_NONE) {
            add_diode_end(c, node, pad, way);
        }
    }
    return unknown;
}

static void add_switch_part(const CpRcCircuit *c, SwitchNode *node, uint32_t part)
{
    for (size_t i = 0U; i < node->part_count; ++i) {
        if (node->parts[i] == part) {
            return;
        }
    }
    if (node->part_count >= (size_t)SWITCH_PARTS) {
        node->crowded = true;
        return;
    }
    node->parts[node->part_count] = part;
    node->part_count++;
    bool unclear = cp_rc_class_of(c, part) == CP_RC_PART_DIODE ? add_diode(c, node, part)
        : add_transistor(c, node, part);
    if (unclear) {
        node->many = part;
        node->vague |= UINT32_C(1) << (uint32_t)(node->part_count - 1U);
    }
}

/* How well an IC with a switch pin fits as the switch. A controller measures at
 * the switch net, and another IC has the transistors: it takes the supply, and
 * it has no feedback pin and no gate drive. */
static unsigned switch_score(const CpRcCircuit *c, uint32_t pad)
{
    static const uint32_t control = (uint32_t)CP_RC_PIN_FEEDBACK | (uint32_t)CP_RC_PIN_DRIVE;
    static const uint32_t input = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SWITCH_SUPPLY;
    char type[CP_NAME_CAP];
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    bool stage = (bool)(cp_rc_part_pin(c, part, control, 0U) == CP_BOARD_NONE
                        && cp_rc_part_pin(c, part, input, 0U) != CP_BOARD_NONE);
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->pin_type, type);
    return (stage ? 2U : 0U) + (cp_text_is(type, "INPUT") ? 0U : 1U);
}

/* True for a switch pin. "L1" can also be a pin for the coil of a radio, so an IC
 * with such a name must have a pin of a converter, or the pin gives power. */
static bool is_switch_pin(const CpRcCircuit *c, uint32_t pad)
{
    static const uint32_t converter = (uint32_t)CP_RC_PIN_FEEDBACK | (uint32_t)CP_RC_PIN_POWER_OUT
        | (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SWITCH_SUPPLY;
    char type[CP_NAME_CAP];
    char name[CP_NAME_CAP];
    if ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_SWITCH) == 0U) {
        return false;
    }
    cp_rc_pad_function(c, pad, name);
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->pin_type, type);
    return (bool)(!cp_rc_name_has(name, " L L1 L2 L3 L4 ") || cp_text_is(type, "POWER_OUT")
                  || cp_rc_part_pin(c, cp_rc_pad_of(c, pad)->footprint, converter, 0U)
                      != CP_BOARD_NONE);
}

static void add_chip_pin(const CpRcCircuit *c, SwitchNode *node, uint32_t pad)
{
    bool named = is_switch_pin(c, pad);
    if (named && node->control == CP_BOARD_NONE
        && cp_rc_part_pin(c, cp_rc_pad_of(c, pad)->footprint, (uint32_t)CP_RC_PIN_FEEDBACK, 0U)
            != CP_BOARD_NONE) {
        node->control = pad;
    }
    if (named && node->pin != CP_BOARD_NONE && switch_score(c, pad) <= switch_score(c, node->pin)) {
        return;
    }
    if (named) {
        node->pin = pad;
        node->chip = cp_rc_pad_of(c, pad)->footprint;
        node->channel = cp_rc_pin_channel(c, pad, (uint32_t)CP_RC_PIN_SWITCH);
    } else if (cp_rc_pad_of(c, pad)->function.len == 0U) {
        node->loose = pad;
    } else if ((cp_rc_pad_bits(c, pad) & (weak_switch | (uint32_t)CP_RC_PIN_POWER_OUT)) != 0U) {
        node->output = pad;
    } else if (cp_rc_pad_bits(c, pad) == 0U) {
        node->other = pad;
    }
}

/* True for a controller of a supply. Its oscillator has a resistor at a pin such
 * as "RT/CT", or it has a pin to compensate its loop and a pin to measure the
 * current. A capacitor at "CT" can also be the delay of a switch for a load. */
static bool controls_supply(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    char name[CP_NAME_CAP];
    bool loop = false;
    bool current = false;
    bool timing = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        if (cp_rc_name_has(name, " RT RTCT RTON RTOFF ")) {
            return true;
        }
        timing = (bool)(timing || cp_rc_name_has(name, " CT RC "));
        loop = (bool)(loop || cp_rc_name_has(name, " COMP "));
        current = (bool)(current || cp_rc_name_has(name, " CS CS+ ISENSE* ISNS* ISEN* SENSE* "));
    }
    return (bool)(loop && (current || timing));
}

/* True for an IC with a pin to compensate its loop, to set its frequency or for the
 * supply of a high transistor. An amplifier or a switch for a load has none. */
static bool has_loop_pin(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    char name[CP_NAME_CAP];
    bool found = false;
    if (controls_supply(c, part)) {
        return true;
    }
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        found = (bool)(found || cp_rc_name_has(name, " COMP~ BOOT~ BST~ CBOOT~ "));
    }
    return (bool)(found
                  && cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_SENSE_WEAK, 0U) == CP_BOARD_NONE);
}

/* True if the feedback net is one of the two nets, or has a resistor to one. If
 * alone, it must have no resistor to another net, except to ground. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool reads(const CpRcCircuit *c, uint32_t feedback, const uint32_t nets[2], bool alone)
{
    bool found = false;
    bool others = false;
    if (feedback == nets[0] || feedback == nets[1]) {
        return true;
    }
    uint32_t pads = cp_rc_net_pads(c, feedback);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, feedback, i))->footprint;
        uint32_t next = cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR
            ? cp_rc_part_across(c, part, feedback) : CP_BOARD_NONE;
        if (next == CP_BOARD_NONE || cp_rc_net_class(c, next) == CP_RC_NET_GROUND) {
            continue;
        }
        bool same = (bool)(next == nets[0] || next == nets[1]);
        found = (bool)(found || same);
        others = (bool)(others || !same);
    }
    return (bool)(found && !(alone && others));
}

/* True if the IC measures the voltage of one of the two nets with a feedback pin. An obligation
 * takes its feedback pin from find_feedback. */
static bool measures(const CpRcCircuit *c, uint32_t chip, const uint32_t nets[2], bool alone)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, chip);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_FEEDBACK) != 0U && cp_rc_net_real(c, net)
            && cp_rc_net_class(c, net) != CP_RC_NET_GROUND && reads(c, net, nets, alone)) {
            return true;
        }
    }
    return false;
}

/* True if the IC measures the voltage at an output of the converter. A linear
 * regulator measures at its own pin, before the inductor. */
static bool measures_output(const CpRcCircuit *c, const SwitchNode *node, uint32_t chip)
{
    const uint32_t outputs[2] = {node->out, node->far};
    return measures(c, chip, outputs, false);
}

/* Many step-down converters have the name "OUT" for the switch pin. A diode to
 * ground shows that it switches, if the IC controls the voltage behind the
 * inductor. The IC can also have the two pins of its transistor. In a step-up
 * converter, the diode goes from the transistor to another supply than the
 * inductor. */
static bool diode_switches(const CpRcCircuit *c, const SwitchNode *node)
{
    uint32_t chip = cp_rc_pad_of(c, node->output)->footprint;
    bool transistor = (bool)((cp_rc_pad_bits(c, node->output) & weak_switch) != 0U);
    bool up = (bool)(transistor && node->rail != CP_BOARD_NONE && node->rail != node->out);
    if (node->diodes == 0U || node->transistors > 0U || (!node->to_ground && !up)) {
        return false;
    }
    bool feedback = transistor
        ? (bool)(cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_FEEDBACK, 0U) != CP_BOARD_NONE)
        : measures_output(c, node, chip);
    return (bool)(feedback || has_loop_pin(c, chip));
}

/* True if a gate driver has the return of its high output on the net. A pin such as
 * "SW" or "AHS" is only a return. "VS" can also be a supply pin. */
static bool has_return(const CpRcCircuit *c, uint32_t net)
{
    return (bool)((c->r->chips[net] & CP_RC_RETURN) != 0U);
}

/* True if the pad can be the source pin for the driver beside this source pad. Its
 * name can show it. A transistor with one gate can also have a pin "SENSE" or "DRIVER",
 * or a second pin "S". A pin such as "NTC2" or "A" is not a source. several is true for
 * more than one gate: then the two pins must belong to one transistor. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool is_beside(const CpRcCircuit *c, uint32_t source, uint32_t pad, bool several)
{
    char name[CP_NAME_CAP];
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    uint32_t bits = cp_rc_pad_bits(c, pad);
    if (net == cp_rc_pad_of(c, source)->net || !cp_rc_net_real(c, net)) {
        return false;
    }
    if (!several) {
        cp_rc_pad_function(c, pad, name);
        return (bool)((bits & ((uint32_t)CP_RC_PIN_SOURCE | (uint32_t)CP_RC_PIN_DRIVER_SOURCE)) != 0U
                      || cp_rc_name_has(name, " SENSE DRIVER "));
    }
    return (bool)((c->r->roles[source].source & c->r->roles[pad].driver) != 0U);
}

/* If this pad of a transistor is at a driver return, mark the nets of its sources. */
static void mark_beside(CpRcCircuit *c, uint32_t pad)
{
    const uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    const bool several = c->r->parts[part].several;
    const uint32_t back = cp_rc_pad_of(c, pad)->net;
    if (back == CP_BOARD_NONE || !has_return(c, back)) {
        return;
    }
    for (uint32_t source = fp->first_pad; source < fp->first_pad + fp->pad_count; ++source) {
        uint32_t net = cp_rc_pad_of(c, source)->net;
        if (net != CP_BOARD_NONE && (cp_rc_pad_bits(c, source) & (uint32_t)CP_RC_PIN_SOURCE) != 0U
            && is_beside(c, source, pad, several)) {
            c->r->chips[net] |= CP_RC_BESIDE;
        }
    }
}

/* Find one time the nets of the sources with a driver return at another source pin of
 * their transistor. */
static void mark_returns(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints; ++part) {
        const CpBoardFootprint *fp = cp_rc_part_of(c, part);
        bool transistor = (bool)(c->r->parts[part].gated && fp->pad_count <= (uint32_t)LINE_PADS);
        for (uint32_t pad = fp->first_pad; transistor && pad < fp->first_pad + fp->pad_count; ++pad) {
            mark_beside(c, pad);
        }
    }
}

/* True if a gate driver has the return of its high output on the net, or on the
 * source pin for the driver of a transistor with its source on the net. So the net
 * switches, also if a small capacitor to ground slows its edges. */
static bool driver_returns(const CpRcCircuit *c, uint32_t net)
{
    return (bool)(has_return(c, net) || ((c->r->chips[net] & CP_RC_BESIDE) != 0U && few_pads(c, net) > 0U));
}

/* Look at all pads of the switch net. Return false if the net cannot be a
 * switch node: ground, a net with a capacitor to ground but without a switch pin,
 * or a connector. */
static bool look_at_node(const CpRcCircuit *c, SwitchNode *node)
{
    uint32_t pads = cp_rc_net_pads(c, node->sw);
    if (cp_rc_net_class(c, node->sw) == CP_RC_NET_GROUND) {
        return false;
    }
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, node->sw, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        CpRcPartClass type = cp_rc_class_of(c, part);
        if (type == CP_RC_PART_CONNECTOR) {
            return false;
        }
        if ((type == CP_RC_PART_TRANSISTOR && cp_rc_carries_current(c, pad)) || (type == CP_RC_PART_DIODE && !cp_rc_limits_voltage(c, part))) {
            add_switch_part(c, node, part);
        } else if (type == CP_RC_PART_IC) {
            add_chip_pin(c, node, pad);
        }
    }
    /* A capacitor that slows the edges is possible only at a known switch pin. */
    if (cp_rc_net_capacitors(c, node->sw) > 0U && node->pin == CP_BOARD_NONE
        && !driver_returns(c, node->sw)) {
        return false;
    }
    if (node->pin == CP_BOARD_NONE && node->output != CP_BOARD_NONE && diode_switches(c, node)) {
        node->pin = node->output;
        node->chip = cp_rc_pad_of(c, node->pin)->footprint;
        node->channel = cp_rc_pin_channel(c, node->pin, (uint32_t)CP_RC_PIN_POWER_OUT);
    }
    if (node->control == CP_BOARD_NONE
        || cp_rc_part_pin(c, node->chip, (uint32_t)CP_RC_PIN_FEEDBACK, 0U) != CP_BOARD_NONE) {
        node->control = node->pin;
    }
    return true;
}

/* True if the other end of the inductor is also a switch pin of the IC. */
static bool second_node(const CpRcCircuit *c, const SwitchNode *node)
{
    uint32_t far = node->chip == CP_BOARD_NONE ? CP_BOARD_NONE
        : cp_rc_part_pad_on(c, node->chip, node->out);
    return (bool)(far != CP_BOARD_NONE && is_switch_pin(c, far));
}

/* The supply net of the best IC pin with one of the bits. The net has a
 * capacitor. The net avoid and the pins of another channel do not count, but the
 * two switch nodes of one inductor are one channel. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t rail_of(const CpRcCircuit *c, const SwitchNode *node, uint32_t bits, uint32_t avoid)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, node->chip);
    CpRcPinQuery query = {node->chip, CP_BOARD_NONE, false, bits, node->channel, CP_BOARD_NONE};
    bool both = second_node(c, node);
    uint32_t best = CP_BOARD_NONE;
    unsigned best_score = 0U;
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        if (net == avoid || cp_rc_net_capacitors(c, net) == 0U
            || cp_rc_net_class(c, net) == CP_RC_NET_GROUND) {
            continue;
        }
        unsigned score = cp_rc_pin_score(c, fp->first_pad + i, &query);
        bool other = (bool)(score > best_score && !both
                            && cp_rc_pin_other_channel(c, fp->first_pad + i, &query));
        if (score > best_score && !other) {
            best = net;
            best_score = score;
        }
    }
    return best;
}

/* True if a pin has the name of a converter input and is on a supply net. Then no
 * other supply pin, such as that of the logic, has the switched current. */
static bool has_input(const CpRcCircuit *c, const SwitchNode *node)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, node->chip);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_POWER_IN) != 0U
            && cp_rc_net_class(c, cp_rc_pad_of(c, pad)->net) == CP_RC_NET_SUPPLY) {
            return true;
        }
    }
    return false;
}

/* The output of a converter has a capacitor to ground. The inductor of an
 * inverting converter goes to ground. */
static bool output_side(const CpRcCircuit *c, uint32_t net)
{
    return (bool)(cp_rc_net_class(c, net) == CP_RC_NET_GROUND
                  || cp_rc_net_capacitors(c, net) > 0U);
}

/* True if the part at a gate only holds its voltage: a capacitor, a diode, the
 * gate of another transistor, or a resistor to ground, to a supply or to the
 * same transistor. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool holds_gate(const CpRcCircuit *c, uint32_t gate, uint32_t pad)
{
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    CpRcPartClass type = cp_rc_class_of(c, part);
    uint32_t next = type == CP_RC_PART_RESISTOR
        ? cp_rc_part_across(c, part, cp_rc_pad_of(c, gate)->net) : CP_BOARD_NONE;
    if (next != CP_BOARD_NONE) {
        return (bool)(cp_rc_net_class(c, next) != CP_RC_NET_SIGNAL
                      || cp_rc_part_pad_on(c, cp_rc_pad_of(c, gate)->footprint, next)
                          != CP_BOARD_NONE);
    }
    return (bool)(type == CP_RC_PART_CAPACITOR || type == CP_RC_PART_DIODE
                  || (type == CP_RC_PART_TRANSISTOR && is_gate(c, pad)));
}

/* True for a gate that nothing on the board switches: it is on ground or on a
 * supply, or all parts at it only hold its voltage. */
static bool is_static_gate(const CpRcCircuit *c, uint32_t gate)
{
    uint32_t net = cp_rc_pad_of(c, gate)->net;
    if (!cp_rc_net_real(c, net) || cp_rc_net_class(c, net) != CP_RC_NET_SIGNAL) {
        return cp_rc_net_real(c, net);
    }
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        if (cp_rc_pad_of(c, pad)->footprint != cp_rc_pad_of(c, gate)->footprint
            && !holds_gate(c, gate, pad)) {
            return false;
        }
    }
    return true;
}

/* True if the IC connects to the gate, directly or through a resistor. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool drives_gate(const CpRcCircuit *c, uint32_t chip, uint32_t gate)
{
    uint32_t net = cp_rc_pad_of(c, gate)->net;
    bool found = (bool)(cp_rc_net_real(c, net) && cp_rc_part_pad_on(c, chip, net) != CP_BOARD_NONE);
    uint32_t pads = found ? 0U : few_pads(c, net);
    for (uint32_t i = 0U; i < pads && !found; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        uint32_t next = cp_rc_across_resistor(c, part, net);
        found = (bool)(next != CP_BOARD_NONE && cp_rc_part_pad_on(c, chip, next) != CP_BOARD_NONE);
    }
    return found;
}

/* True if a pin of the part has one of the names. */
static bool has_pin_name(const CpRcCircuit *c, uint32_t part, const char *names)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    char name[CP_NAME_CAP];
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        if (cp_rc_name_has(name, names)) {
            return true;
        }
    }
    return false;
}

/* True if the gate is on the net or has a resistor to it. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool gate_follows(const CpRcCircuit *c, uint32_t gate, uint32_t net)
{
    uint32_t own = cp_rc_pad_of(c, gate)->net;
    bool found = (bool)(own == net);
    uint32_t pads = found ? 0U : few_pads(c, own);
    for (uint32_t i = 0U; i < pads && !found; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, own, i))->footprint;
        found = (bool)(cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR
                       && cp_rc_part_across(c, part, own) == net);
    }
    return found;
}

/* True if a transistor of the part on the net has a gate that follows the other net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool part_follows(const CpRcCircuit *c, uint32_t part, uint32_t net, uint32_t other)
{
    uint32_t gate = gate_at(c, part, net, 0U);
    for (uint32_t step = 0U; step < (uint32_t)GATES_COMPARED && gate != CP_BOARD_NONE; ++step) {
        if (gate_follows(c, gate, other)) {
            return true;
        }
        gate = gate_at(c, part, net, gate + 1U);
    }
    c->r->crowded_part = gate == CP_BOARD_NONE ? c->r->crowded_part : part;
    return false;
}

/* True if the net has a transistor whose gate follows the other net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool controls_back(const CpRcCircuit *c, uint32_t net, uint32_t other)
{
    uint32_t pads = few_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        if (!is_gate(c, pad) && part_follows(c, cp_rc_pad_of(c, pad)->footprint, net, other)) {
            return true;
        }
    }
    return false;
}

/* True if the gate follows a net whose transistors follow this one. Four such
 * transistors replace the diodes of a bridge rectifier. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool is_crossed(const CpRcCircuit *c, uint32_t gate, uint32_t net)
{
    uint32_t own = cp_rc_pad_of(c, gate)->net;
    uint32_t pads = few_pads(c, own);
    bool found = (bool)(pads > 0U && controls_back(c, own, net));
    for (uint32_t i = 0U; i < pads && !found; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, own, i))->footprint;
        uint32_t next = cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR
            ? cp_rc_part_across(c, part, own) : CP_BOARD_NONE;
        found = (bool)(next != CP_BOARD_NONE && next != net
                       && cp_rc_net_class(c, next) == CP_RC_NET_SIGNAL && controls_back(c, next, net));
    }
    return found;
}

/* Look at the gates of a part on the net that the IC drives. first is the net of the first
 * gate, or CP_BOARD_NONE. Return true for a second gate net. */
static bool drives_other(const CpRcCircuit *c, const uint32_t parts[2], uint32_t net, uint32_t *first)
{
    uint32_t gate = gate_at(c, parts[1], net, 0U);
    for (uint32_t step = 0U; step < (uint32_t)GATES_COMPARED && gate != CP_BOARD_NONE; ++step) {
        uint32_t own = cp_rc_pad_of(c, gate)->net;
        bool driven = drives_gate(c, parts[0], gate);
        if (driven && *first != CP_BOARD_NONE && *first != own) {
            return true;
        }
        *first = driven ? own : *first;
        gate = gate_at(c, parts[1], net, gate + 1U);
    }
    c->r->crowded_part = gate == CP_BOARD_NONE ? c->r->crowded_part : parts[1];
    return false;
}

/* True if the IC drives two transistors at the net, each with its own gate net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool drives_two(const CpRcCircuit *c, uint32_t chip, uint32_t net)
{
    uint32_t first = CP_BOARD_NONE;
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        const uint32_t parts[2] = {chip, cp_rc_pad_of(c, pad)->footprint};
        if (!is_gate(c, pad) && drives_other(c, parts, net, &first)) {
            return true;
        }
    }
    return false;
}

/* True if an IC takes its input from the net and drives two transistors there. It
 * replaces the diodes of a bridge rectifier. A gate driver has its input at
 * another net. The two lines of a rectifier can have the names "L" and "R". A pin
 * such as "PA0/IN1" of a processor has several functions and only measures. */
static bool is_rectified(const CpRcCircuit *c, uint32_t net)
{
    static const uint32_t input = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_DRIVE_IN;
    char name[CP_NAME_CAP];
    uint32_t last = CP_BOARD_NONE;
    uint32_t pads = few_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        cp_rc_pad_function(c, pad, name);
        uint32_t bits = cp_rc_pad_bits(c, pad);
        bool line = (bool)((bits & (uint32_t)CP_RC_PIN_MAINS) != 0U
                           || ((bits & input) != 0U && strchr(name, '/') == NULL)
                           || (cp_rc_name_has(name, " L ") && has_pin_name(c, part, " R "))
                           || (cp_rc_name_has(name, " R ") && has_pin_name(c, part, " L ")));
        if (!line || part == last || cp_rc_class_of(c, part) != CP_RC_PART_IC) {
            continue;
        }
        if (drives_two(c, part, net)) {
            return true;
        }
        last = part;
    }
    return false;
}

/* True if a transistor of the part on the switch net can switch. Without a pin with the name
 * of a gate or base, nothing shows that it cannot. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool part_switches(const CpRcCircuit *c, uint32_t part, uint32_t sw)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    bool known = false;
    CpRecogRoles there = roles_on(c, part, sw, &known);
    bool found = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        unsigned char own = c->r->roles[pad].gate;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (net == CP_BOARD_NONE || own == 0U
            || (known && (own & (unsigned char)(there.source | there.drain)) == 0U)) {
            continue;
        }
        found = true;
        if (net != sw && !is_static_gate(c, pad) && !is_crossed(c, pad, sw)) {
            return true;
        }
    }
    return !found;
}

/* True if a transistor at the net can switch. The transistor of a protection
 * against the wrong polarity has only resistors and a diode at its gate. Those of
 * a rectifier follow the voltage at its input. */
static bool can_switch(const CpRcCircuit *c, const SwitchNode *node)
{
    if (is_rectified(c, node->sw)) {
        return false;
    }
    for (size_t i = 0U; i < node->part_count; ++i) {
        uint32_t part = node->parts[i];
        if (cp_rc_class_of(c, part) == CP_RC_PART_TRANSISTOR && part_switches(c, part, node->sw)) {
            return true;
        }
    }
    return false;
}

/* True if one of these transistors in the package of the pin can switch: its gate or base is
 * not fixed. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool gates_work(const CpRcCircuit *c, uint32_t far, uint32_t sw, unsigned char transistors)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, far)->footprint);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        unsigned char gate = c->r->roles[pad].gate;
        bool own = (bool)(gate != 0U && (transistors == 0U || (gate & transistors) != 0U));
        if (own && cp_rc_pad_of(c, pad)->net != sw && !is_static_gate(c, pad)) {
            return true;
        }
    }
    return false;
}

/* True if the pin is the other end of a transistor at the switch net that can switch. known
 * is false if a pin at the net does not show its transistor. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool end_works(const CpRcCircuit *c, uint32_t pad, uint32_t sw, CpRecogRoles there, bool known)
{
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    CpRecogRoles own = cp_rc_roles_of(c, pad);
    unsigned char transistors = (unsigned char)((own.source & there.drain) | (own.drain & there.source));
    bool other = (bool)(transistors == 0U && cp_rc_roles_known(own) && known);
    return (bool)(net != CP_BOARD_NONE && net != sw && !other && cp_rc_carries_current(c, pad)
                  && gates_work(c, pad, sw, transistors));
}

/* True if a transistor to the supply and a transistor to ground can switch. A transistor
 * whose gate is on a fixed voltage or on the switch net is always on, or only a diode. */
static bool both_switch(const CpRcCircuit *c, const SwitchNode *node)
{
    bool high = false;
    bool low = false;
    for (size_t i = 0U; i < node->part_count; ++i) {
        const CpBoardFootprint *fp = cp_rc_part_of(c, node->parts[i]);
        bool known = false;
        CpRecogRoles there = roles_on(c, node->parts[i], node->sw, &known);
        for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
            uint32_t net = cp_rc_pad_of(c, pad)->net;
            bool works = end_works(c, pad, node->sw, there, known);
            bool supply = (bool)(net == node->rail || net == node->second || net == node->head);
            bool ground = (bool)(cp_rc_net_class(c, net) == CP_RC_NET_GROUND
                                 || (node->shunt != CP_BOARD_NONE && net == node->foot));
            high = (bool)(high || (works && supply));
            low = (bool)(low || (works && ground));
        }
    }
    return (bool)(high && low);
}

/* A controller with only an external transistor has no pin on the switch net. Its
 * gate drive output shows which IC it is. */
static void find_controller(const CpRcCircuit *c, SwitchNode *node)
{
    uint32_t series = CP_BOARD_NONE;
    for (size_t i = 0U; i < node->part_count && node->control == CP_BOARD_NONE; ++i) {
        uint32_t gate = gate_at(c, node->parts[i], node->sw, 0U);
        uint32_t net = gate == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, gate)->net;
        if (cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL && cp_rc_net_real(c, net)) {
            node->control = cp_rc_chip_pin(c, net, drive_pins, CP_BOARD_NONE, &series);
        }
    }
}

/* A pin of the transistor with this gate. A dual transistor has two sources.
 * Return CP_BOARD_NONE if the names do not say which pin is correct. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t gate_partner(const CpRcCircuit *c, uint32_t gate, uint32_t bits)
{
    CpRcPinQuery query = {cp_rc_pad_of(c, gate)->footprint, CP_BOARD_NONE, false, bits,
                          cp_rc_pin_channel(c, gate, (uint32_t)CP_RC_PIN_GATE), gate};
    if (c->r->parts[query.part].several) {
        return cp_rc_partner(c, gate, bits);
    }
    uint32_t pin = cp_rc_best_pin(c, &query);
    return pin == CP_BOARD_NONE || cp_rc_pin_other_channel(c, pin, &query) ? CP_BOARD_NONE : pin;
}

/* True if the driver has its input and its output at the two ends of the
 * transistor, as a controller that replaces a diode. */
static bool across_driver(const CpRcCircuit *c, uint32_t chip, const uint32_t pads[2])
{
    static const uint32_t in = (uint32_t)CP_RC_PIN_ANODE | (uint32_t)CP_RC_PIN_POWER_IN;
    static const uint32_t out = (uint32_t)CP_RC_PIN_CATHODE | (uint32_t)CP_RC_PIN_POWER_OUT;
    if (pads[0] == CP_BOARD_NONE || pads[1] == CP_BOARD_NONE
        || !cp_rc_net_real(c, cp_rc_pad_of(c, pads[0])->net)
        || !cp_rc_net_real(c, cp_rc_pad_of(c, pads[1])->net)) {
        return false;
    }
    bool from = false;
    bool to = false;
    const CpBoardFootprint *fp = cp_rc_part_of(c, chip);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        uint32_t bits = cp_rc_pad_bits(c, pad);
        from = (bool)(from || (net == cp_rc_pad_of(c, pads[0])->net && (bits & in) != 0U));
        to = (bool)(to || (net == cp_rc_pad_of(c, pads[1])->net && (bits & out) != 0U));
    }
    return (bool)(from && to);
}

/* True if the transistor connects its source to the net, and the IC that drives it
 * has no return for its gate there and no pin for a high output. Such an IC cannot
 * switch fast: it switches a load, or it limits the current of a supply. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool drives_slowly(const CpRcCircuit *c, uint32_t chip, uint32_t gate, uint32_t net)
{
    static const uint32_t measured = (uint32_t)CP_RC_PIN_FEEDBACK | (uint32_t)CP_RC_PIN_SENSE
        | (uint32_t)CP_RC_PIN_POWER_OUT;
    uint32_t source = gate_partner(c, gate, (uint32_t)CP_RC_PIN_SOURCE);
    if (source == CP_BOARD_NONE || cp_rc_pad_of(c, source)->net != net
        || cp_rc_drives_high(c, chip)) {
        return false;
    }
    const CpBoardFootprint *fp = cp_rc_part_of(c, chip);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if (cp_rc_pad_of(c, pad)->net == net && (cp_rc_pad_bits(c, pad) & measured) == 0U) {
            return false;
        }
    }
    return true;
}

/* True if the IC and its transistor are an ideal diode or a slow switch, and not
 * the switch of a converter. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool replaces_diode(const CpRcCircuit *c, uint32_t chip, uint32_t gate, uint32_t net)
{
    const uint32_t pads[2] = {gate_partner(c, gate, (uint32_t)CP_RC_PIN_SOURCE),
                              gate_partner(c, gate, (uint32_t)CP_RC_PIN_DRAIN)};
    return (bool)(drives_slowly(c, chip, gate, net) || across_driver(c, chip, pads));
}

/* True if an IC that controls the voltage behind the inductor drives the
 * transistor. A transistor that switches a load can also have a diode and a filter
 * at its output. Its controller measures before the filter. */
static bool is_controlled(const CpRcCircuit *c, const SwitchNode *node)
{
    const uint32_t before[2] = {node->sw, node->sw};
    SwitchNode copy = *node;
    if (copy.control == CP_BOARD_NONE) {
        find_controller(c, &copy);
    }
    uint32_t chip = copy.control == CP_BOARD_NONE ? CP_BOARD_NONE
        : cp_rc_pad_of(c, copy.control)->footprint;
    if (chip == CP_BOARD_NONE
        || measures(c, chip, before, true)) {
        return false;
    }
    for (size_t i = 0U; i < node->part_count; ++i) {
        uint32_t gate = gate_at(c, node->parts[i], node->sw, 0U);
        if (gate != CP_BOARD_NONE && replaces_diode(c, chip, gate, node->sw)) {
            return false;
        }
    }
    return (bool)(cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_FEEDBACK, 0U) != CP_BOARD_NONE
                  || has_loop_pin(c, chip));
}

/* Return 2 for a converter, 1 for a possible one and 0 for another circuit. */
static unsigned judge_node(const CpRcCircuit *c, const SwitchNode *node)
{
    if (node->rail != CP_BOARD_NONE && node->rail == node->out && node->second == CP_BOARD_NONE) {
        return 0U; /* The diode is across the coil of a relay or a valve. */
    }
    bool output = output_side(c, node->out);
    bool both = (bool)(!output && second_node(c, node));
    if (node->pin != CP_BOARD_NONE && (output || both)) {
        return 2U;
    }
    bool rails = (bool)(node->to_ground && node->rail != CP_BOARD_NONE);
    bool inverting = (bool)(cp_rc_net_class(c, node->out) == CP_RC_NET_GROUND);
    bool diode = (bool)(node->diodes > 0U && (node->to_ground || inverting));
    if (output && (rails || diode) && can_switch(c, node)) {
        bool bridge = (bool)(rails && (node->low_side || driver_returns(c, node->sw)));
        /* Without a supply at the transistor, nothing shows where its current comes from. */
        bool fed = (bool)(inverting || node->rail != CP_BOARD_NONE || node->named);
        return bridge || (fed && is_controlled(c, node)) ? 2U : 1U;
    }
    bool named = (bool)(node->other != CP_BOARD_NONE || node->output != CP_BOARD_NONE);
    bool unknown = (bool)(named && node->diodes > 0U && node->to_ground);
    return node->pin != CP_BOARD_NONE || (output && (node->loose != CP_BOARD_NONE || unknown))
        ? 1U : 0U;
}

static void converter_facts(CpRcCircuit *c, const SwitchNode *node)
{
    CpRcItem sw = cp_rc_item_net(node->sw);
    CpRcItem out = cp_rc_item_net(node->out);
    cp_rc_match_fact(c, "$1 connects $2 and $3.", cp_rc_item_part(node->inductor), sw,
                     cp_rc_item_net(node->far));
    if (node->series != CP_BOARD_NONE) {
        cp_rc_match_fact(c, "$1 connects $2 and $3.", cp_rc_item_part(node->series),
                         cp_rc_item_net(node->far), out);
    }
    if (node->pin != CP_BOARD_NONE) {
        cp_rc_match_fact(c, node->pin == node->output
                             ? "$1 is the output or transistor of an IC, and a diode is on its net."
                             : "$1 has the pin name of a switch node.", cp_rc_item_pad(node->pin),
                         cp_rc_item_none(), cp_rc_item_none());
    }
    for (size_t i = 0U; i < node->part_count && i < 2U; ++i) {
        cp_rc_match_fact(c, ((node->vague >> i) & 1U) != 0U ? "$1 connects to $2." : "$1 switches $2.",
                         cp_rc_item_part(node->parts[i]), sw, cp_rc_item_none());
    }
    if (cp_rc_net_class(c, node->out) == CP_RC_NET_GROUND) {
        cp_rc_match_fact(c, "$1 is ground, as in an inverting converter.", out,
                         cp_rc_item_none(), cp_rc_item_none());
    } else if (cp_rc_net_capacitors(c, node->out) > 0U) {
        cp_rc_match_fact(c, "$1 has a capacitor to ground.", out, cp_rc_item_none(),
                         cp_rc_item_none());
    } else if (cp_rc_net_class(c, node->out) == CP_RC_NET_SIGNAL && second_node(c, node)) {
        cp_rc_match_fact(c, "$1 is a second switch node of the same IC.", out, cp_rc_item_none(),
                         cp_rc_item_none());
    }
}

/* Name a transistor or diode of the loop that is not one of the first two. */
static void loop_fact(CpRcCircuit *c, const SwitchNode *node, uint32_t pad)
{
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    for (size_t i = 2U; i < node->part_count; ++i) {
        if (node->parts[i] == part) {
            cp_rc_match_fact(c, "$1 switches $2.", cp_rc_item_part(part), cp_rc_item_net(node->sw),
                             cp_rc_item_none());
        }
    }
}

static uint32_t pad_or_none(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    return part == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_part_pad_on(c, part, net);
}

/* The pad of a package on the net, or on a ground net if net is CP_BOARD_NONE, whose
 * transistor has its other end in roles. Without such a pad, a pin without a known
 * transistor counts, for example that of a diode in the package. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t joined_pad(const CpRcCircuit *c, uint32_t part, uint32_t net, CpRecogRoles roles)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t other = CP_BOARD_NONE;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t own = cp_rc_pad_of(c, pad)->net;
        bool there = net == CP_BOARD_NONE ? (bool)(cp_rc_net_class(c, own) == CP_RC_NET_GROUND)
            : (bool)(own == net);
        CpRecogRoles found = cp_rc_roles_of(c, pad);
        if (!there || !cp_rc_carries_current(c, pad)) {
            continue;
        }
        if (cp_rc_roles_joined(found, roles)) {
            return pad;
        }
        bool open = (bool)(!cp_rc_roles_known(found) || !cp_rc_roles_known(roles));
        other = open && other == CP_BOARD_NONE ? pad : other;
    }
    return other;
}

/* The pad of a diode at the switch net sw whose other end is on the net, or on a ground net
 * if net is CP_BOARD_NONE. A diode without names has the first pad there. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t diode_pad(const CpRcCircuit *c, uint32_t part, uint32_t sw, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t own = cp_rc_pad_of(c, pad)->net;
        bool there = net == CP_BOARD_NONE ? (bool)(cp_rc_net_class(c, own) == CP_RC_NET_GROUND)
            : (bool)(own == net);
        if (there && way_from(c, sw, pad) != CP_RC_DIODE_NONE) {
            return pad;
        }
    }
    return CP_BOARD_NONE;
}

/* The same for a transistor or diode at the switch net sw. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t switched_pad(const CpRcCircuit *c, uint32_t part, uint32_t sw, uint32_t net)
{
    bool known = false;
    CpRecogRoles there = roles_on(c, part, sw, &known);
    return cp_rc_class_of(c, part) == CP_RC_PART_DIODE ? diode_pad(c, part, sw, net)
        : joined_pad(c, part, net, there);
}

/* The pad on the net, or on ground if the net is CP_BOARD_NONE, of the first
 * transistor or diode at the switch node. A transistor comes before a diode
 * beside it, because it carries most of the current. */
static uint32_t switch_pad(const CpRcCircuit *c, const SwitchNode *node, uint32_t net)
{
    uint32_t diode = CP_BOARD_NONE;
    for (size_t i = 0U; i < node->part_count; ++i) {
        uint32_t pad = switched_pad(c, node->parts[i], node->sw, net);
        if (pad != CP_BOARD_NONE && cp_rc_class_of(c, node->parts[i]) == CP_RC_PART_TRANSISTOR) {
            return pad;
        }
        diode = diode == CP_BOARD_NONE ? pad : diode;
    }
    return diode;
}

/* The pin of the high or low element in the IC. */
static uint32_t chip_element(const CpRcCircuit *c, const SwitchNode *node, uint32_t net)
{
    static const uint32_t power = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SUPPLY
        | (uint32_t)CP_RC_PIN_POWER_OUT | (uint32_t)CP_RC_PIN_DRAIN
        | (uint32_t)CP_RC_PIN_SWITCH_WEAK;
    /* The other end of the transistor carries the switched current. */
    CpRcPinQuery query = {node->chip, net, (bool)(net == CP_BOARD_NONE), weak_switch,
                          node->channel, node->pin};
    uint32_t pad = node->pin == node->output ? cp_rc_best_pin(c, &query) : CP_BOARD_NONE;
    if (pad != CP_BOARD_NONE && (cp_rc_pad_bits(c, pad) & weak_switch) != 0U) {
        return pad;
    }
    query.bits = net == CP_BOARD_NONE ? (uint32_t)CP_RC_PIN_GROUND : power;
    return cp_rc_best_pin(c, &query);
}

/* The pad of the high or low element: a part at the switch node or a pin of the
 * IC. */
static uint32_t element_pad(const CpRcCircuit *c, const SwitchNode *node, uint32_t net)
{
    uint32_t pad = switch_pad(c, node, net);
    return pad != CP_BOARD_NONE || node->chip == CP_BOARD_NONE ? pad : chip_element(c, node, net);
}

/* The first pin of the part on the net with one of the bits, or CP_BOARD_NONE. */
static uint32_t pin_there(const CpRcCircuit *c, const uint32_t place[2], uint32_t bits)
{
    uint32_t pad = cp_rc_part_pin(c, place[0], bits, 0U);
    for (uint32_t i = 0U; i < cp_rc_part_of(c, place[0])->pad_count && pad != CP_BOARD_NONE; ++i) {
        if (cp_rc_pad_of(c, pad)->net == place[1]) {
            return pad;
        }
        pad = cp_rc_part_pin(c, place[0], bits, pad + 1U);
    }
    return CP_BOARD_NONE;
}

/* True if the IC steps the voltage up: a diode goes to a supply that is not the
 * input of the IC. Then its own transistor goes to ground, and a diode to ground
 * beside it only limits the voltage. */
static bool steps_up(const CpRcCircuit *c, const SwitchNode *node)
{
    static const uint32_t input = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SUPPLY;
    if (node->chip == CP_BOARD_NONE || node->transistors > 0U || node->rail == CP_BOARD_NONE
        || node->rail == node->out) {
        return false;
    }
    const uint32_t place[2] = {node->chip, node->rail};
    return (bool)(pin_there(c, place, input) == CP_BOARD_NONE);
}

/* The pad of the low element that is nearest to ground. A transistor with a
 * sense resistor to ground comes before a diode beside it and before a pin of
 * the controller. */
static uint32_t low_pad(const CpRcCircuit *c, const SwitchNode *node)
{
    uint32_t low = switch_pad(c, node, CP_BOARD_NONE);
    uint32_t foot = node->shunt == CP_BOARD_NONE ? CP_BOARD_NONE : switch_pad(c, node, node->foot);
    bool diode = (bool)(low != CP_BOARD_NONE
                        && cp_rc_class_of(c, cp_rc_pad_of(c, low)->footprint) == CP_RC_PART_DIODE);
    if (foot != CP_BOARD_NONE && (low == CP_BOARD_NONE || diode)) {
        return foot;
    }
    if (diode && steps_up(c, node)) {
        uint32_t pad = chip_element(c, node, CP_BOARD_NONE);
        return pad == CP_BOARD_NONE ? low : pad;
    }
    /* A controller has no transistor of its own between the switch net and its
     * ground pin. */
    bool controller = (bool)(node->transistors > 0U && node->chip != CP_BOARD_NONE
                             && cp_rc_part_pin(c, node->chip, (uint32_t)CP_RC_PIN_DRIVE, 0U)
                                 != CP_BOARD_NONE);
    return low == CP_BOARD_NONE && !controller ? element_pad(c, node, CP_BOARD_NONE) : low;
}

/* The pad on the switch net of the element that has this pad at its other end, or
 * CP_BOARD_NONE if the names do not show it. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t end_pad(const CpRcCircuit *c, uint32_t pad, uint32_t sw)
{
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    CpRcPartClass type = cp_rc_class_of(c, part);
    CpRecogRoles own = cp_rc_roles_of(c, pad);
    if (type != CP_RC_PART_TRANSISTOR && type != CP_RC_PART_DIODE) {
        return cp_rc_part_pad_on(c, part, sw);
    }
    for (uint32_t i = fp->first_pad; i < fp->first_pad + fp->pad_count; ++i) {
        CpRcDiodeWay way = cp_rc_diode_way(c, i, pad);
        bool joined = type == CP_RC_PART_DIODE || !cp_rc_roles_known(own)
            ? (bool)(way == CP_RC_DIODE_FORWARD || way == CP_RC_DIODE_BACK)
            : (bool)(cp_rc_carries_current(c, i) && cp_rc_roles_joined(cp_rc_roles_of(c, i), own));
        if (joined && cp_rc_pad_of(c, i)->net == sw) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

/* The loop with the switched current: capacitor, high element, switch node, low element,
 * capacitor. */
typedef struct {
    uint32_t cap;
    uint32_t high;
    uint32_t low;
    uint32_t shunt;  /* A sense resistor between the low element and the ground, or none. */
    uint32_t ground; /* The ground net where the switched current goes back to the capacitor. */
} PowerLoop;

/* Find the capacitor between the supply and the ground of the switched current. The low
 * element can be at this ground, or a sense resistor can be between them. */
static void close_loop(const CpRcCircuit *c, const SwitchNode *node, PowerLoop *loop)
{
    uint32_t foot = cp_rc_pad_of(c, loop->low)->net;
    CpRcItem sw = cp_rc_item_net(node->sw);
    CpRcPlace place = {node->hot, foot, loop->high};
    if (cp_rc_net_class(c, foot) == CP_RC_NET_GROUND) {
        loop->ground = foot;
        loop->cap = cp_rc_select_capacitor(c, CP_OBL_SWITCHING_LOOP_LENGTH, sw, &place);
    }
    if (loop->cap == CP_BOARD_NONE) {
        loop->shunt = node->shunt != CP_BOARD_NONE && foot == node->foot ? node->shunt : ground_shunt(c, foot);
        place.ground = loop->shunt == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_part_across(c, loop->shunt, foot);
        loop->ground = place.ground == CP_BOARD_NONE ? loop->ground : place.ground;
        loop->cap = cp_rc_select_capacitor(c, CP_OBL_SWITCHING_LOOP_LENGTH, sw, &place);
    }
}

static PowerLoop find_loop(const CpRcCircuit *c, const SwitchNode *node)
{
    PowerLoop loop = {CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE};
    if (node->hot == CP_BOARD_NONE) {
        return loop;
    }
    loop.high = element_pad(c, node, node->top == CP_BOARD_NONE ? node->hot : node->head);
    loop.low = low_pad(c, node);
    if (loop.high != CP_BOARD_NONE && loop.low != CP_BOARD_NONE) {
        close_loop(c, node, &loop);
    }
    return loop;
}

/* Record the pads of a proven loop in the order of the current. */
static void prove_pads(CpRcCircuit *c, const SwitchNode *node, const PowerLoop *loop, uint32_t number)
{
    const bool apart = (bool)(cp_rc_pad_of(c, loop->high)->footprint != cp_rc_pad_of(c, loop->low)->footprint);
    const uint32_t foot = cp_rc_pad_of(c, loop->low)->net;
    const uint32_t pads[10] = {
        cp_rc_part_pad_on(c, loop->cap, node->hot), pad_or_none(c, node->top, node->hot),
        pad_or_none(c, node->top, node->head), loop->high,
        apart ? end_pad(c, loop->high, node->sw) : CP_BOARD_NONE,
        apart ? end_pad(c, loop->low, node->sw) : CP_BOARD_NONE, loop->low,
        pad_or_none(c, loop->shunt, foot), pad_or_none(c, loop->shunt, loop->ground),
        cp_rc_part_pad_on(c, loop->cap, loop->ground)
    };
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_LOOP + number, cp_rc_item_pad(pads[i]));
    }
}

/* Propose the obligations of a proven loop. */
static void propose_loop(CpRcCircuit *c, const SwitchNode *node, const PowerLoop *loop, uint32_t number)
{
    CpRcItem sw = cp_rc_item_net(node->sw);
    if (cp_rc_net_class(c, node->out) == CP_RC_NET_GROUND) {
        cp_rc_match_missing(c, "$1 is in an inverting converter. Its loop has two capacitors, so it has no obligation for this loop.",
                            sw);
        return;
    }
    loop_fact(c, node, loop->high);
    loop_fact(c, node, loop->low);
    cp_rc_match_fact(c, "$1 connects $2 to ground beside the switch.", cp_rc_item_part(loop->cap),
                     cp_rc_item_net(node->hot), cp_rc_item_none());
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_LOOP + number);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SERVES, (uint32_t)CP_RC_SLOT_SWITCH + number / 2U);
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_LOOP_LENGTH, "The loop with the switched current is short.");
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_LOOP_LAYERS, "The loop with the switched current uses few layers.");
}

/* Record the nets with the current of the circuit. */
static void prove_current(CpRcCircuit *c, const uint32_t *nets, uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        if (cp_rc_net_real(c, nets[i]) && cp_rc_net_class(c, nets[i]) != CP_RC_NET_GROUND) {
            cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_POWER + i, cp_rc_item_net(nets[i]));
        }
    }
}

/* Propose the obligations of the current in the nets from the number first. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void propose_current(CpRcCircuit *c, uint32_t first, uint32_t count)
{
    for (uint32_t i = first; i < first + count; ++i) {
        const uint32_t slot = (uint32_t)CP_RC_SLOT_POWER + i;
        if (cp_rc_proven_object(c, slot).index == CP_BOARD_NONE) {
            continue;
        }
        cp_rc_draft_begin(c);
        cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, slot);
        cp_rc_draft_propose(c, CP_OBL_CURRENT_COPPER_WIDTH,
                            "The copper of the power path is wide enough for its current.");
        cp_rc_draft_propose(c, CP_OBL_CURRENT_DENSITY,
                            "No branch of the power path has too much current for its copper.");
        cp_rc_draft_propose(c, CP_OBL_CURRENT_VIA_COUNT,
                            "Each layer change of the power path has enough vias.");
    }
}

/* True if the net is a power net of the converter. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool is_power_net(const SwitchNode *nodes, size_t count, uint32_t net)
{
    bool power = (bool)(net == nodes[0].out || net == nodes[0].far);
    for (size_t i = 0U; i < count; ++i) {
        power = (bool)(power || net == nodes[i].sw || net == nodes[i].hot);
    }
    return power;
}

/* The pins that read the output of a converter. */
typedef struct {
    uint32_t pin;    /* It reads the output through a resistor. CP_BOARD_NONE if there is none, or if two
                      * pins on two nets fit equally. */
    uint32_t direct; /* It is at the output itself, such as "VOS" or "FB" for a fixed output. */
    bool two;        /* Two pins on two nets fit equally. */
    bool down;       /* A feedback pin reads the net behind the inductor. */
    bool up;         /* None does, but one reads the supply of the switched current. */
    bool known;      /* The names and parts show which net is the output. */
} Feedback;

/* The IC that controls the converter, and the channel of its pins. */
static CpRcPinQuery feedback_query(const CpRcCircuit *c, const SwitchNode *node)
{
    char channel = node->channel;
    if (node->control != node->pin) {
        channel = cp_rc_pin_channel(c, node->control, node->chip == CP_BOARD_NONE
                                        ? drive_pins : (uint32_t)CP_RC_PIN_SWITCH);
    }
    const CpRcPinQuery query = {cp_rc_pad_of(c, node->control)->footprint, CP_BOARD_NONE, false,
                                (uint32_t)CP_RC_PIN_FEEDBACK, channel, CP_BOARD_NONE};
    return query;
}

/* How well a pin fits as a feedback pin: 0 without the name or a net of its own. The pin of
 * another channel is not correct, unless one inductor has two switch nodes. */
static unsigned feedback_score(const CpRcCircuit *c, uint32_t pad, const CpRcPinQuery *query, bool two_nodes)
{
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    /* Read the name of a pin only if it can be a feedback pin. */
    if ((cp_rc_pad_bits(c, pad) & query->bits) == 0U || !cp_rc_net_real(c, net)
        || cp_rc_net_class(c, net) == CP_RC_NET_GROUND || (!two_nodes && cp_rc_pin_other_channel(c, pad, query))) {
        return 0U;
    }
    return cp_rc_pin_score(c, pad, query);
}

/* Find the pins that read one of the two nets. Return false if there is none. A pin with the
 * name of a feedback pin that reads neither net, such as "FB" for the compensation, is not
 * one of them. */
static bool read_output(const CpRcCircuit *c, const CpRcPinQuery *query, bool two_nodes, const uint32_t nets[2],
                        Feedback *found)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, query->part);
    unsigned best = 0U;
    unsigned direct = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        unsigned score = feedback_score(c, pad, query, two_nodes);
        if (score == 0U || !reads(c, net, nets, false)) {
            continue;
        }
        if (net == nets[0] || net == nets[1]) {
            found->direct = score > direct ? pad : found->direct;
            direct = score > direct ? score : direct;
            continue;
        }
        if (score == best && cp_rc_pad_of(c, found->pin)->net != net) {
            found->two = true;
        }
        if (score > best) {
            found->pin = pad;
            found->two = false;
            best = score;
        }
    }
    found->pin = found->two ? CP_BOARD_NONE : found->pin;
    return (bool)(best > 0U || direct > 0U);
}

/* True if a feedback pin of the IC reads this net. */
static bool feedback_reads(const CpRcCircuit *c, const SwitchNode *node, uint32_t net)
{
    Feedback found = {CP_BOARD_NONE, CP_BOARD_NONE, false, false, false, false};
    const uint32_t nets[2] = {net, net};
    if (node->control == CP_BOARD_NONE || net == CP_BOARD_NONE) {
        return false;
    }
    const CpRcPinQuery query = feedback_query(c, node);
    return read_output(c, &query, false, nets, &found);
}

/* True if the IC has a pin with the name of a feedback pin on a net of its own. */
static bool has_feedback(const CpRcCircuit *c, const SwitchNode *node)
{
    if (node->control == CP_BOARD_NONE) {
        return false;
    }
    const CpRcPinQuery query = feedback_query(c, node);
    const CpBoardFootprint *fp = cp_rc_part_of(c, query.part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if (!is_power_net(node, 1U, cp_rc_pad_of(c, pad)->net) && feedback_score(c, pad, &query, false) > 0U) {
            return true;
        }
    }
    return false;
}

/* True if the IC gives this supply itself: "VCC" can be an output for the logic. */
static bool gives_supply(const CpRcCircuit *c, uint32_t pad)
{
    char type[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->pin_type, type);
    return (bool)(cp_text_is(type, "POWER_OUT") || cp_text_is(type, "OUTPUT"));
}

/* True for a pin that takes a supply for logic or for analog circuits, such as
 * "VIO". It never supplies the switches. */
static bool is_logic_supply(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    cp_rc_pad_function(c, pad, name);
    return cp_rc_name_has(name, " VIO~ IO IOVDD* VDDIO* VCCIO* AVDD* AVCC* DVDD* DVCC* VDDA* VCCA* ");
}

/* True for a pin that can be the input of the switches. The type of the pin also
 * shows that, for a name that no rule knows. */
static bool takes_supply(const CpRcCircuit *c, uint32_t pad)
{
    char type[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->pin_type, type);
    bool supply = (bool)((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_SUPPLY) != 0U);
    bool unknown = (bool)(cp_rc_pad_bits(c, pad) == 0U && cp_text_is(type, "POWER_IN"));
    return (bool)((supply && !gives_supply(c, pad)) || unknown);
}

/* The only supply net of the IC, for an IC without an input with a known name.
 * If there are several, no name says which one the switches use. */
static uint32_t only_supply(const CpRcCircuit *c, const SwitchNode *node, bool *several)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, node->chip);
    uint32_t found = CP_BOARD_NONE;
    bool logic = true;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (net == found || net == node->out || cp_rc_net_capacitors(c, net) == 0U
            || cp_rc_net_class(c, net) == CP_RC_NET_GROUND || !takes_supply(c, pad)) {
            continue;
        }
        *several = (bool)(*several || found != CP_BOARD_NONE);
        found = net;
        logic = (bool)(logic && is_logic_supply(c, pad));
    }
    *several = (bool)(*several || (found != CP_BOARD_NONE && logic));
    return *several ? CP_BOARD_NONE : found;
}

/* True if a part with two nets of this class, such as a resistor, connects them. */
static bool linked(const CpRcCircuit *c, uint32_t left, uint32_t right, bool any)
{
    uint32_t pads = left == CP_BOARD_NONE || right == CP_BOARD_NONE ? 0U : cp_rc_net_pads(c, left);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, left, i))->footprint;
        CpRcPartClass type = cp_rc_class_of(c, part);
        bool resistor = (bool)(type == CP_RC_PART_RESISTOR && (any || c->r->parts[part].series));
        if ((resistor || type == CP_RC_PART_BEAD) && cp_rc_part_across(c, part, left) == right) {
            return true;
        }
    }
    return false;
}

/* Choose between the input pin and the output pin of the IC. If one of them is
 * at the inductor, the other one has the switched current. If none is, the
 * feedback divider or the filter of the input pin shows it. */
static uint32_t choose_rail(const CpRcCircuit *c, SwitchNode *node, uint32_t in, uint32_t output)
{
    if (output == CP_BOARD_NONE || output == in) {
        return in == node->out ? CP_BOARD_NONE : in;
    }
    if (in == node->out) {
        return output;
    }
    const bool feedback = has_feedback(c, node);
    const bool behind = (bool)(feedback_reads(c, node, node->out) || feedback_reads(c, node, node->far));
    if ((!behind && feedback_reads(c, node, output)) || linked(c, in, node->out, false)) {
        return output;
    }
    uint32_t own = rail_of(c, node, (uint32_t)CP_RC_PIN_POWER_OUT, CP_BOARD_NONE);
    if (in != CP_BOARD_NONE
        && (own == node->out || behind || !feedback)) {
        node->unclear = (bool)(own != node->out && !behind && !feedback);
        return node->unclear ? CP_BOARD_NONE : in;
    }
    node->unclear = true; /* The IC measures neither of the two nets. */
    return CP_BOARD_NONE;
}

/* The other end of a transistor in the IC, such as "D" for "S". A sense resistor
 * can be between it and the supply. */
static bool find_weak_rail(const CpRcCircuit *c, SwitchNode *node)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, node->chip);
    if (node->pin != node->output || !node->to_ground
        || (cp_rc_pad_bits(c, node->pin) & weak_switch) == 0U) {
        return false;
    }
    node->hot = rail_of(c, node, weak_switch, CP_BOARD_NONE);
    for (uint32_t pad = fp->first_pad;
         pad < fp->first_pad + fp->pad_count && node->hot == CP_BOARD_NONE; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if ((cp_rc_pad_bits(c, pad) & weak_switch) != 0U && net != node->sw
            && cp_rc_net_real(c, net)) {
            node->top = supply_shunt(c, net, &node->hot);
            node->head = net;
        }
    }
    return (bool)(node->hot != CP_BOARD_NONE);
}

/* The loop with the switched current is at the input of a step-down converter
 * and at the output of a step-up converter. The first switch node of a buck-boost
 * converter switches its input. */
static void find_hot_net(const CpRcCircuit *c, SwitchNode *node, bool buck_boost)
{
    bool several = false;
    node->hot = node->rail;
    if (node->hot != CP_BOARD_NONE || node->chip == CP_BOARD_NONE || node->open
        || find_weak_rail(c, node)) {
        return;
    }
    uint32_t in = rail_of(c, node, (uint32_t)CP_RC_PIN_SWITCH_SUPPLY, CP_BOARD_NONE);
    if (in == CP_BOARD_NONE) {
        in = rail_of(c, node, (uint32_t)CP_RC_PIN_POWER_IN, CP_BOARD_NONE);
    }
    bool named = (bool)(in != CP_BOARD_NONE || has_input(c, node));
    if (!named) {
        in = only_supply(c, node, &several);
    }
    uint32_t output = rail_of(c, node, (uint32_t)CP_RC_PIN_POWER_OUT, node->out);
    if (in == CP_BOARD_NONE && (named || several)
        && !feedback_reads(c, node, output)) {
        return;
    }
    if (in != CP_BOARD_NONE && !buck_boost) {
        node->hot = choose_rail(c, node, in, output);
    } else {
        node->hot = in == CP_BOARD_NONE ? output : in;
    }
}

/* The second switch node of a buck-boost converter switches its output. */
static void find_hot_output(const CpRcCircuit *c, SwitchNode *node)
{
    node->hot = node->rail != CP_BOARD_NONE ? node->rail
        : rail_of(c, node, (uint32_t)CP_RC_PIN_POWER_OUT, CP_BOARD_NONE);
}

/* Say why a converter has no obligation for its feedback net. A half bridge
 * without an inductor has no feedback net. */
static void feedback_missing(CpRcCircuit *c, const SwitchNode *node, const Feedback *feedback)
{
    if (node->inductor == CP_BOARD_NONE) {
        return;
    }
    if (node->control == CP_BOARD_NONE) {
        cp_rc_match_missing(c, "No controller was found for the converter at $1, so no obligation names its feedback net.",
                            cp_rc_item_net(node->sw));
        return;
    }
    uint32_t chip = cp_rc_pad_of(c, node->control)->footprint;
    const char *text = "No feedback pin of $1 reads the output of this converter.";
    text = feedback->known ? text
        : "Nothing shows which side of the converter of $1 is its output, so no obligation names its feedback net.";
    text = cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_FEEDBACK, 0U) == CP_BOARD_NONE
        ? "No pin of $1 has the name of a feedback pin." : text;
    text = feedback->two ? "Two feedback pins of $1 read the output, and nothing shows which one is correct." : text;
    cp_rc_match_missing(c, text, cp_rc_item_part(chip));
}

/* Record the net or the pin that reads the output. */
static void prove_feedback(CpRcCircuit *c, const SwitchNode *node, const Feedback *feedback)
{
    if (feedback->pin != CP_BOARD_NONE) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_FEEDBACK, cp_rc_item_net(cp_rc_pad_of(c, feedback->pin)->net));
    } else if (!feedback->two) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_OUTPUT, cp_rc_item_pad(feedback->direct));
    }
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_INDUCTOR, cp_rc_item_part(node->inductor));
}

static void propose_feedback(CpRcCircuit *c, const SwitchNode *node, const Feedback *feedback, uint32_t count)
{
    const bool direct = (bool)(cp_rc_proven_object(c, (uint32_t)CP_RC_SLOT_OUTPUT).index != CP_BOARD_NONE);
    if (!direct && cp_rc_proven_object(c, (uint32_t)CP_RC_SLOT_FEEDBACK).index == CP_BOARD_NONE) {
        feedback_missing(c, node, feedback);
        return;
    }
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, direct ? (uint32_t)CP_RC_SLOT_OUTPUT : (uint32_t)CP_RC_SLOT_FEEDBACK);
    for (uint32_t i = 0U; i < count; ++i) {
        cp_rc_draft_proven(c, CP_OBL_ROLE_AWAY_FROM, (uint32_t)CP_RC_SLOT_SWITCH + i);
    }
    cp_rc_draft_proven(c, CP_OBL_ROLE_AWAY_FROM, (uint32_t)CP_RC_SLOT_INDUCTOR);
    if (direct) {
        cp_rc_draft_propose(c, CP_OBL_GENERAL_PERSON_CHECK,
                            "The sense trace starts at the output capacitor and stays away from the switch node.");
        return;
    }
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
                        "The feedback net stays away from the switch node and the inductor.");
}

/* The same switch net with its second supply as the output. */
static SwitchNode second_output(const SwitchNode *node)
{
    SwitchNode other = *node;
    other.hot = node->second;
    other.top = CP_BOARD_NONE;
    return other;
}

/* ---- What proves a converter ------------------------------------------- */

/* The names of the outputs for the low transistor of a half bridge. */
static const char low_outputs[] = " LO# ALO BLO LODRV# LDRV# LG# BG# LGATE# LVG# GL# GATEL# DRVL# DRVLO DL# ";

/* An IC with an output name such as "OUT" is a gate driver only if it has a
 * logic input and no amplifier input, or if it controls a supply. */
static bool is_driver(const CpRcCircuit *c, uint32_t pin)
{
    uint32_t chip = cp_rc_pad_of(c, pin)->footprint;
    if ((cp_rc_pad_bits(c, pin) & (uint32_t)CP_RC_PIN_DRIVE) != 0U) {
        return true;
    }
    return (bool)(controls_supply(c, chip)
                  || (cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_DRIVE_IN, 0U) != CP_BOARD_NONE
                      && cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_SENSE_WEAK
                                       | (uint32_t)CP_RC_PIN_FEEDBACK, 0U) == CP_BOARD_NONE));
}

/* True if the IC has a logic input on a signal that goes to another part, and that is not
 * on one of the two nets of its transistor. The input of a controller that replaces a
 * diode is on such a net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool has_signal_input(const CpRcCircuit *c, uint32_t chip, uint32_t left, uint32_t right)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, chip);
    /* Many drivers have the inputs "IN+" and "IN-", as an amplifier. */
    bool driver = (bool)(cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_DRIVE, 0U) != CP_BOARD_NONE
                         && cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_FEEDBACK, 0U) == CP_BOARD_NONE);
    /* With a gate output and a pin "OUT", the pin "IN" is the start of a power path. */
    bool path = (bool)(cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_DRIVE, 0U) != CP_BOARD_NONE
                       && has_pin_name(c, chip, " OUT VOUT OUTPUT "));
    char name[CP_NAME_CAP];
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        cp_rc_pad_function(c, pad, name);
        bool input = (bool)((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_DRIVE_IN) != 0U
                            || (driver && cp_rc_name_has(name, " IN+ IN- ")));
        input = (bool)(input && !(path && cp_rc_name_has(name, " IN INPUT ")));
        if (input && cp_rc_net_real(c, net)
            && cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL && net != left && net != right) {
            return true;
        }
    }
    return false;
}

/* The value of a resistor in micro ohm, or 0. */
static uint64_t resistance(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    uint64_t micro = 0U;
    return cp_rc_part_value(c, part, value) && cp_rc_value_ohms(value, &micro) ? micro : 0U;
}

/* True if a capacitor connects the two nets. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool has_capacitor(const CpRcCircuit *c, uint32_t net, uint32_t other)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (cp_rc_class_of(c, part) == CP_RC_PART_CAPACITOR && cp_rc_part_across(c, part, net) == other) {
            return true;
        }
    }
    return false;
}

/* True if a supply pin of the driver has a capacitor to the net. Then the net is the return of
 * its outputs, also if it switches or is negative. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool returns_supply(const CpRcCircuit *c, uint32_t chip, uint32_t net)
{
    static const uint32_t supplies = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    const CpBoardFootprint *fp = cp_rc_part_of(c, chip);
    uint32_t last = CP_BOARD_NONE;
    char name[CP_NAME_CAP];
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t own = cp_rc_pad_of(c, pad)->net;
        cp_rc_pad_function(c, pad, name);
        bool supply = (bool)((cp_rc_pad_bits(c, pad) & supplies) != 0U || cp_rc_name_has(name, cp_rc_high_supplies));
        if (!supply || own == last || !cp_rc_net_real(c, own) || own == net) {
            continue;
        }
        if (has_capacitor(c, own, net)) {
            return true;
        }
        last = own; /* Many pins can have one net. */
    }
    return false;
}

/* True for the ground of the floating side of a driver, such as "VSSA" or "VEE2": it is on a
 * net with a capacitor to the supply of this side. */
static bool is_floating_ground(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    cp_rc_pad_function(c, pad, name);
    return (bool)(cp_rc_net_real(c, net)
                  && ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GROUND) != 0U || cp_rc_name_has(name, " VEE# "))
                  && returns_supply(c, cp_rc_pad_of(c, pad)->footprint, net));
}

/* True if the capacitor at the switch net only slows its edges or holds the supply of a
 * high output: its other net is ground, it has a resistor, or it has the pin of this
 * supply. An isolated driver has its supply pin there, and its ground at the switch net. A
 * capacitor to another inductor or to a diode belongs to another converter. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool knows_capacitor(const CpRcCircuit *c, uint32_t part, uint32_t sw)
{
    static const uint32_t supplies = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    uint32_t net = cp_rc_part_across(c, part, sw);
    bool resistor = false;
    bool other = false;
    char name[CP_NAME_CAP];
    if (!cp_rc_net_real(c, net) || cp_rc_net_class(c, net) == CP_RC_NET_GROUND) {
        return true;
    }
    const uint32_t pads = few_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        CpRcPartClass type = cp_rc_class_of(c, cp_rc_pad_of(c, pad)->footprint);
        cp_rc_pad_function(c, pad, name);
        bool floating = (bool)(type == CP_RC_PART_IC && (cp_rc_pad_bits(c, pad) & supplies) != 0U
                               && cp_rc_part_pad_on(c, cp_rc_pad_of(c, pad)->footprint, sw) != CP_BOARD_NONE);
        if (floating || (type == CP_RC_PART_IC && cp_rc_name_has(name, cp_rc_high_supplies))) {
            return true;
        }
        resistor = (bool)(resistor || type == CP_RC_PART_RESISTOR);
        other = (bool)(other || (type != CP_RC_PART_RESISTOR && type != CP_RC_PART_CAPACITOR));
    }
    return (bool)(resistor && !other);
}

/* True if the net has a pad of another part than this one. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool has_other_part(const CpRcCircuit *c, uint32_t net, uint32_t part)
{
    uint32_t pads = net == CP_BOARD_NONE ? 0U : cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        if (cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint != part) {
            return true;
        }
    }
    return false;
}

/* True if the IC has an output for a gate that goes to another part. An IC with its own
 * transistors can have such a pin only for a measurement. */
static bool drives_outside(const CpRcCircuit *c, uint32_t chip)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, chip);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_DRIVE) != 0U && has_other_part(c, cp_rc_pad_of(c, pad)->net, chip)) {
            return true;
        }
    }
    return false;
}

/* True if the name shows why an IC has this pin at a switch net. */
static bool knows_pin(const CpRcCircuit *c, const SwitchNode *node, uint32_t pad)
{
    static const uint32_t known = (uint32_t)CP_RC_PIN_SWITCH | (uint32_t)CP_RC_PIN_SENSE
        | (uint32_t)CP_RC_PIN_SENSE_WEAK | (uint32_t)CP_RC_PIN_FEEDBACK;
    return (bool)((cp_rc_pad_bits(c, pad) & known) != 0U || cp_rc_is_high_return(c, pad)
                  || pad == node->pin || is_floating_ground(c, pad));
}

/* True if the rules can explain this part at the switch net. bridge: a half bridge without
 * an inductor of its own, so its load can be any part. */
static bool knows_part(const CpRcCircuit *c, const SwitchNode *node, uint32_t pad, bool bridge)
{
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    CpRcPartClass type = cp_rc_class_of(c, part);
    bool single = (bool)(c->r->parts[part].ends[0] == CP_BOARD_NONE && cp_rc_part_of(c, part)->pad_count == 1U);
    if (type == CP_RC_PART_TRANSISTOR || type == CP_RC_PART_NOT_FITTED || single) {
        return true; /* The rule for the elements looks at the transistors. */
    }
    if (type == CP_RC_PART_DIODE) {
        bool listed = cp_rc_limits_voltage(c, part);
        for (size_t i = 0U; i < node->part_count; ++i) {
            listed = (bool)(listed || node->parts[i] == part);
        }
        return listed;
    }
    if (type == CP_RC_PART_IC) {
        return knows_pin(c, node, pad);
    }
    if (type == CP_RC_PART_CAPACITOR) {
        return knows_capacitor(c, part, node->sw);
    }
    return (bool)(bridge || part == node->inductor
                  || (type == CP_RC_PART_RESISTOR && resistance(c, part) > UINT64_C(1000000)));
}

/* The first part at the switch net that the rules cannot explain, or CP_BOARD_NONE. */
static uint32_t unknown_part(const CpRcCircuit *c, const SwitchNode *node, bool bridge)
{
    uint32_t pads = cp_rc_net_pads(c, node->sw);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, node->sw, i);
        if (!knows_part(c, node, pad, bridge)) {
            return cp_rc_pad_of(c, pad)->footprint;
        }
    }
    return CP_BOARD_NONE;
}

/* True if the net is one end of the loop: ground, a supply of the switch, or the net of a
 * sense resistor. */
static bool is_loop_net(const CpRcCircuit *c, const SwitchNode *node, uint32_t net)
{
    return (bool)(net != CP_BOARD_NONE
                  && (cp_rc_net_class(c, net) == CP_RC_NET_GROUND || net == node->rail || net == node->second
                      || (node->top != CP_BOARD_NONE && net == node->head)
                      || (node->shunt != CP_BOARD_NONE && net == node->foot)));
}

/* What one transistor of a package does at the switch net. */
typedef struct {
    bool ends;   /* Its gate and its other end are known, and the other end is in the loop. */
    bool driven; /* An IC has the output for its gate. */
} KnownSwitch;

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static KnownSwitch know_switch(const CpRcCircuit *c, const SwitchNode *node, uint32_t part, unsigned bit)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    KnownSwitch known = {false, false};
    bool other = false;
    bool gate = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        CpRecogRoles own = cp_rc_roles_of(c, pad);
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (((own.source | own.drain) & bit) != 0U && net != node->sw && cp_rc_net_real(c, net)) {
            other = true;
            known.ends = is_loop_net(c, node, net);
        }
        if ((own.gate & bit) != 0U && net != node->sw) {
            uint32_t series = CP_BOARD_NONE;
            uint32_t output = cp_rc_net_real(c, net) && cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL
                ? cp_rc_chip_pin(c, net, drive_pins, CP_BOARD_NONE, &series) : CP_BOARD_NONE;
            gate = (bool)(own.gate == bit);
            known.driven = (bool)(output != CP_BOARD_NONE && is_driver(c, output));
        }
    }
    known.ends = (bool)(known.ends && other && gate);
    return known;
}

/* Look at each transistor at the switch net. ends and driven are true only if they are true
 * for all of them. */
static KnownSwitch know_switches(const CpRcCircuit *c, const SwitchNode *node)
{
    KnownSwitch all = {(bool)(node->vague == 0U && node->odd == CP_BOARD_NONE && !node->crowded), true};
    for (size_t i = 0U; i < node->part_count; ++i) {
        uint32_t part = node->parts[i];
        bool known = false;
        CpRecogRoles there = roles_on(c, part, node->sw, &known);
        if (cp_rc_class_of(c, part) != CP_RC_PART_TRANSISTOR) {
            continue;
        }
        const unsigned at = (unsigned)there.source | (unsigned)there.drain;
        all.ends = (bool)(all.ends && known && at != 0U && (there.source & there.drain) == 0U);
        for (unsigned bit = 1U; bit < 256U; bit <<= 1U) {
            KnownSwitch own = (at & bit) != 0U ? know_switch(c, node, part, bit) : all;
            all.ends = (bool)(all.ends && own.ends);
            all.driven = (bool)(all.driven && own.driven);
        }
    }
    return all;
}

/* True if the pin is the only ground pin of the IC that can have the switched current.
 * Another ground pin that fits as well must be on the same net. */
static bool only_return(const CpRcCircuit *c, const SwitchNode *node, uint32_t pad)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, node->chip);
    CpRcPinQuery query = {node->chip, CP_BOARD_NONE, true, (uint32_t)CP_RC_PIN_GROUND, node->channel, CP_BOARD_NONE};
    unsigned best = cp_rc_pin_score(c, pad, &query);
    if ((cp_rc_pad_bits(c, pad) & weak_switch) != 0U) {
        return true; /* The pin of the transistor itself. */
    }
    for (uint32_t other = fp->first_pad; other < fp->first_pad + fp->pad_count; ++other) {
        if (cp_rc_pad_of(c, other)->net != cp_rc_pad_of(c, pad)->net && cp_rc_pin_score(c, other, &query) >= best) {
            return false;
        }
    }
    return true;
}

/* True if the pin of the IC at this net has the name of the necessary function. An IC with
 * the outputs for external transistors has no transistor of its own at this side. */
static bool chip_element_known(const CpRcCircuit *c, const SwitchNode *node, uint32_t pad, bool high)
{
    static const uint32_t supplies = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SWITCH_SUPPLY
        | (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_OUT;
    uint32_t chip = cp_rc_pad_of(c, pad)->footprint;
    uint32_t wanted = (high ? supplies : (uint32_t)CP_RC_PIN_GROUND)
        | (node->pin == node->output ? weak_switch : 0U);
    CpRcPinQuery query = {chip, CP_BOARD_NONE, false, wanted, node->channel, CP_BOARD_NONE};
    bool drives = drives_outside(c, chip);
    bool other = high ? (bool)(has_pin_name(c, chip, low_outputs) && !has_pin_name(c, chip, cp_rc_high_outputs))
        : (bool)(has_pin_name(c, chip, cp_rc_high_outputs) && !has_pin_name(c, chip, low_outputs));
    return (bool)(chip == node->chip && (cp_rc_pad_bits(c, pad) & wanted) != 0U
                  && !cp_rc_pin_other_channel(c, pad, &query) && (!drives || other)
                  && (high || only_return(c, node, pad)));
}

/* True if the names prove both elements of the loop, and its capacitor was found. */
static bool knows_loop(const CpRcCircuit *c, const SwitchNode *node, const PowerLoop *loop)
{
    if (loop->cap == CP_BOARD_NONE || loop->high == CP_BOARD_NONE || loop->low == CP_BOARD_NONE) {
        return false;
    }
    const uint32_t pads[2] = {loop->high, loop->low};
    bool known = (bool)(loop->high != loop->low);
    unsigned diodes = 0U;
    for (size_t i = 0U; i < 2U; ++i) {
        CpRcPartClass type = cp_rc_class_of(c, cp_rc_pad_of(c, pads[i])->footprint);
        known = (bool)(known && end_pad(c, pads[i], node->sw) != CP_BOARD_NONE
                       && (type != CP_RC_PART_IC || chip_element_known(c, node, pads[i], (bool)(i == 0U))));
        diodes += type == CP_RC_PART_DIODE ? 1U : 0U;
    }
    /* Two diodes cannot switch. */
    return (bool)(known && diodes < 2U);
}

/* True if the IC at the switch net reads the net behind the inductor, or has its output pin there. */
static bool measures_output_net(const CpRcCircuit *c, const SwitchNode *node, const Feedback *feedback)
{
    const uint32_t places[2][2] = {{node->chip, node->out}, {node->chip, node->far}};
    return (bool)(pin_there(c, places[0], (uint32_t)CP_RC_PIN_POWER_OUT) != CP_BOARD_NONE
                  || pin_there(c, places[1], (uint32_t)CP_RC_PIN_POWER_OUT) != CP_BOARD_NONE
                  || (feedback->down && cp_rc_pad_of(c, node->control)->footprint == node->chip));
}

/* True for a pin with an unknown name that is a signal: an input, an output or an enable. */
static bool is_signal(const CpRcCircuit *c, uint32_t pad)
{
    char type[CP_NAME_CAP];
    char name[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->pin_type, type);
    cp_rc_pad_function(c, pad, name);
    return (bool)(cp_rc_name_starts(type, "INPUT") || cp_rc_name_starts(type, "OUTPUT")
                  || cp_rc_name_starts(type, "OPEN_") || cp_rc_name_starts(type, "TRI_STATE")
                  || cp_rc_name_has(name, " EN* SD~ NSD~ SHDN* DIS* FAULT* FLT* DT~ NC PG~ PGOOD "));
}

/* True if the names show that no pin of the IC is its input. A pin with an unknown name on
 * another net than ground can be the input. */
static bool has_no_input(const CpRcCircuit *c, uint32_t chip)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, chip);
    static const uint32_t input = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SWITCH_SUPPLY
        | (uint32_t)CP_RC_PIN_SUPPLY;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        uint32_t bits = cp_rc_pad_bits(c, pad);
        bool open = (bool)(cp_rc_net_real(c, net) && cp_rc_net_class(c, net) != CP_RC_NET_GROUND);
        if ((bits & input) != 0U || (open && bits == 0U && !is_signal(c, pad))) {
            return false;
        }
    }
    return true;
}

/* True if the inductor of a step-up converter in one IC is at the input of the IC, directly or
 * through a resistor, or if the names show that the IC has no input pin, as one with three
 * pins. */
static bool feeds_inductor(const CpRcCircuit *c, const SwitchNode *node)
{
    static const uint32_t input = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SUPPLY;
    uint32_t pad = cp_rc_part_pin(c, node->chip, input, 0U);
    bool found = has_no_input(c, node->chip);
    for (uint32_t i = 0U; i < cp_rc_part_of(c, node->chip)->pad_count && pad != CP_BOARD_NONE && !found; ++i) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        found = (bool)(net == node->out || net == node->far || linked(c, net, node->out, false));
        pad = cp_rc_part_pin(c, node->chip, input, pad + 1U);
    }
    return found;
}

/* True if the IC of a step-up converter measures the supply behind the diode, or takes its
 * own supply before the inductor. An IC that measures before the inductor steps down. */
static bool raises_voltage(const CpRcCircuit *c, const SwitchNode *node, const Feedback *feedback)
{
    static const uint32_t input = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SUPPLY;
    const uint32_t places[2][2] = {{node->chip, node->out}, {node->chip, node->far}};
    return (bool)(!feedback->down && (feedback->up || pin_there(c, places[0], input) != CP_BOARD_NONE
                                      || pin_there(c, places[1], input) != CP_BOARD_NONE));
}

/* True if the switched current has one supply. A transistor or a diode at the switch net
 * goes there, or the pin of the transistor in the IC. If not, the IC has both transistors:
 * then its input pin is there and it measures the voltage behind the inductor, or its
 * output pin is there and its input is at the inductor. two: the inductor
 * has two switch nodes, so its two ends show nothing. */
static bool knows_rail(const CpRcCircuit *c, const SwitchNode *node, const Feedback *feedback, bool two)
{
    static const uint32_t input = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SWITCH_SUPPLY
        | (uint32_t)CP_RC_PIN_SUPPLY;
    if (node->hot == CP_BOARD_NONE || node->unclear || node->more_rails
        || (node->second != CP_BOARD_NONE && node->transistors > 0U)) {
        return false;
    }
    if (node->hot == node->rail) {
        return (bool)(node->transistors > 0U || (steps_up(c, node) && raises_voltage(c, node, feedback)));
    }
    if (node->chip == CP_BOARD_NONE || node->transistors > 0U) {
        return false;
    }
    const uint32_t place[2] = {node->chip, node->hot};
    if (node->pin == node->output
        && (node->top != CP_BOARD_NONE || pin_there(c, place, weak_switch) != CP_BOARD_NONE)) {
        return true;
    }
    bool takes = (bool)(pin_there(c, place, input) != CP_BOARD_NONE);
    bool gives = (bool)(pin_there(c, place, (uint32_t)CP_RC_PIN_POWER_OUT) != CP_BOARD_NONE);
    return (bool)((gives && (two || feeds_inductor(c, node)))
                  || (takes && (two || measures_output_net(c, node, feedback))));
}

/* True if the names show that the two transistors of a half bridge switch: a driver has its
 * return on the net, or it has a logic input. A switch for a load can also have a
 * transistor that empties its output. */
static bool bridge_switches(const CpRcCircuit *c, const SwitchNode *node)
{
    SwitchNode copy = *node;
    find_controller(c, &copy);
    return (bool)(driver_returns(c, node->sw)
                  || (copy.control != CP_BOARD_NONE
                      && has_signal_input(c, cp_rc_pad_of(c, copy.control)->footprint, node->sw, node->rail)));
}

/* Say which part at the switch node the names do not explain. */
static void node_lacks(CpRcCircuit *c, const SwitchNode *node)
{
    if (node->many != CP_BOARD_NONE) {
        cp_rc_match_lacks(c, CP_RC_PROOF_ELEMENTS | CP_RC_PROOF_CONTROL | CP_RC_PROOF_RAIL | CP_RC_PROOF_LOOP,
                          "The pin names of $1 do not show which of its pins belong to one transistor or diode.",
                          cp_rc_item_part(node->many));
    } else if (node->odd != CP_BOARD_NONE) {
        cp_rc_match_lacks(c, CP_RC_PROOF_ELEMENTS, "The other end or the direction of $1 does not fit a converter.",
                          cp_rc_item_part(node->odd));
    } else if (node->more_rails) {
        cp_rc_match_lacks(c, CP_RC_PROOF_RAIL, "The parts at $1 go to more than two supplies.", cp_rc_item_net(node->sw));
    }
    if (node->crowded) {
        cp_rc_match_lacks(c, CP_RC_PROOF_ELEMENTS, "More than 32 transistors and diodes are at $1.", cp_rc_item_net(node->sw));
    }
}

/* True for an inverting converter: its inductor goes to a net with the name of a ground, and
 * a part at the switch net goes to another net than the ground and the input. */
static bool is_inverting(const CpRcCircuit *c, const SwitchNode *node)
{
    char name[CP_NAME_CAP];
    cp_rc_net_name(c, node->out, name);
    return (bool)(cp_rc_name_ground(name) && !node->to_ground && node->rail != CP_BOARD_NONE);
}

/* ---- The output of a converter ----------------------------------------- */

/* The direction in which a converter changes the voltage. */
typedef enum {
    WAY_UNKNOWN = 0,
    WAY_DOWN = 1, /* From the supply of the switched current to the net behind the inductor. */
    WAY_UP = 2    /* From the net behind the inductor to this supply. */
} Way;

/* The two directions that the names of the supply pins show. */
typedef struct {
    bool forward;
    bool back;
} Shown;

/* Look at the pins of the IC at two nets. An input pin at the first net or an output pin at the
 * second one shows the direction from the first to the second. */
static Shown show_way(const CpRcCircuit *c, uint32_t chip, const uint32_t nets[2], uint32_t input)
{
    const uint32_t places[2][2] = {{chip, nets[0]}, {chip, nets[1]}};
    static const uint32_t output = (uint32_t)CP_RC_PIN_POWER_OUT;
    const Shown shown = {
        (bool)(pin_there(c, places[0], input) != CP_BOARD_NONE || pin_there(c, places[1], output) != CP_BOARD_NONE),
        (bool)(pin_there(c, places[1], input) != CP_BOARD_NONE || pin_there(c, places[0], output) != CP_BOARD_NONE)
    };
    return shown;
}

/* The direction between two nets from the names of the supply pins: 1 from the first to the
 * second net, 2 back, 0 not known. A pin such as "VIN" comes before a pin such as "VCC", because
 * an IC can take its own supply from its output. */
static unsigned pins_show(const CpRcCircuit *c, uint32_t chip, const uint32_t nets[2])
{
    static const uint32_t power = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SWITCH_SUPPLY;
    Shown shown = show_way(c, chip, nets, power);
    if (!shown.forward && !shown.back) {
        shown = show_way(c, chip, nets, power | (uint32_t)CP_RC_PIN_SUPPLY);
    }
    if (shown.forward == shown.back) {
        return 0U;
    }
    return shown.forward ? 1U : 2U;
}

/* True if the net is the ground side of the switch node, or the net given. */
static bool is_end(const CpRcCircuit *c, const SwitchNode *node, uint32_t end, uint32_t net)
{
    if (end == CP_BOARD_NONE || end == node->sw) {
        return false;
    }
    if (net == CP_BOARD_NONE) {
        return (bool)(cp_rc_net_class(c, end) == CP_RC_NET_GROUND
                      || (node->shunt != CP_BOARD_NONE && end == node->foot));
    }
    return (bool)(end == net || (net == node->hot && end == node->head));
}

/* True if a transistor of the part goes from the switch net to this net, or to ground without a
 * net. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool part_goes(const CpRcCircuit *c, const SwitchNode *node, uint32_t part, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    bool known = false;
    const CpRecogRoles there = roles_on(c, part, node->sw, &known);
    const unsigned own = (unsigned)there.source | (unsigned)there.drain;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count && own != 0U; ++pad) {
        const CpRecogRoles roles = cp_rc_roles_of(c, pad);
        if (is_end(c, node, cp_rc_pad_of(c, pad)->net, net)
            && (own & ((unsigned)roles.source | (unsigned)roles.drain)) != 0U) {
            return true;
        }
    }
    return false;
}

/* The same for all parts at the switch net. */
static bool transistor_goes(const CpRcCircuit *c, const SwitchNode *node, uint32_t net)
{
    bool found = false;
    for (size_t i = 0U; i < node->part_count && !found; ++i) {
        found = part_goes(c, node, node->parts[i], net);
    }
    return found;
}

/* The direction of a switch node with an own transistor. A transistor at one side and a diode at
 * the other one show it. With two transistors only the names of the supply pins do. */
static Way way_of_transistors(const CpRcCircuit *c, const SwitchNode *node, unsigned pins)
{
    const bool high = transistor_goes(c, node, node->hot);
    const bool low = transistor_goes(c, node, CP_BOARD_NONE);
    if (high && low) {
        return pins == 1U ? WAY_DOWN : (pins == 2U ? WAY_UP : WAY_UNKNOWN);
    }
    if (high && node->to_ground && pins != 2U) {
        return WAY_DOWN;
    }
    return low && node->hot == node->rail && pins != 1U ? WAY_UP : WAY_UNKNOWN;
}

/* The direction of one switch node. */
static Way way_of(const CpRcCircuit *c, const SwitchNode *node)
{
    if (node->hot == CP_BOARD_NONE || node->control == CP_BOARD_NONE) {
        return WAY_UNKNOWN;
    }
    const uint32_t chip = cp_rc_pad_of(c, node->control)->footprint;
    const uint32_t ends[2][2] = {{node->hot, node->out}, {node->hot, node->far}};
    unsigned pins = pins_show(c, chip, ends[0]);
    const unsigned far = node->far == node->out ? pins : pins_show(c, chip, ends[1]);
    pins = pins == 0U || far == 0U ? pins + far : (pins == far ? pins : 0U);
    if (node->transistors > 0U) {
        return way_of_transistors(c, node, pins);
    }
    if (node->hot == node->rail) {
        return steps_up(c, node) ? WAY_UP : WAY_UNKNOWN;
    }
    /* The IC has one transistor with the names of its pins, and a diode goes to ground. */
    const uint32_t places[2][2] = {{node->chip, node->hot}, {node->chip, node->head}};
    if (node->chip != CP_BOARD_NONE && node->pin == node->output && node->to_ground
        && (pin_there(c, places[0], weak_switch) != CP_BOARD_NONE
            || (node->head != CP_BOARD_NONE && pin_there(c, places[1], weak_switch) != CP_BOARD_NONE))) {
        return pins == 2U ? WAY_UNKNOWN : WAY_DOWN;
    }
    return pins == 1U ? WAY_DOWN : (pins == 2U ? WAY_UP : WAY_UNKNOWN);
}

/* The negative output of an inverting converter: the net of its diode, not that of its
 * transistor or of an input pin of its IC. */
static uint32_t negative_output(const CpRcCircuit *c, const SwitchNode *node)
{
    static const uint32_t input = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SWITCH_SUPPLY
        | (uint32_t)CP_RC_PIN_SUPPLY;
    const uint32_t nets[2] = {node->rail, node->second};
    uint32_t found = CP_BOARD_NONE;
    size_t count = 0U;
    for (size_t i = 0U; i < 2U; ++i) {
        const uint32_t place[2] = {cp_rc_pad_of(c, node->control)->footprint, nets[i]};
        if (nets[i] != CP_BOARD_NONE && pin_there(c, place, input) == CP_BOARD_NONE
            && !transistor_goes(c, node, nets[i])) {
            found = nets[i];
            count++;
        }
    }
    return count == 1U ? found : CP_BOARD_NONE;
}

/* Find the output of the converter: the net behind the inductor of a step-down converter, or
 * the supply that receives the current of a step-up converter, an inverting converter or a
 * converter with two switch nodes. Return false if nothing proves it. */
static bool find_output(const CpRcCircuit *c, const SwitchNode *nodes, size_t count, uint32_t outputs[2])
{
    const SwitchNode *first = &nodes[0];
    outputs[1] = CP_BOARD_NONE;
    if (count > 1U) {
        const uint32_t chip = cp_rc_pad_of(c, first->control)->footprint;
        const uint32_t ends[2] = {nodes[0].hot, nodes[1].hot};
        const unsigned pins = ends[0] == CP_BOARD_NONE || ends[1] == CP_BOARD_NONE ? 0U : pins_show(c, chip, ends);
        outputs[0] = pins == 0U ? CP_BOARD_NONE : ends[pins == 1U ? 1U : 0U];
        return (bool)(pins != 0U);
    }
    if (cp_rc_net_class(c, first->out) == CP_RC_NET_GROUND) {
        outputs[0] = negative_output(c, first);
        return (bool)(outputs[0] != CP_BOARD_NONE);
    }
    const Way way = way_of(c, first);
    outputs[0] = way == WAY_DOWN ? first->out : first->hot;
    outputs[1] = way == WAY_DOWN ? first->far : first->second;
    return (bool)(way != WAY_UNKNOWN);
}

/* Find the pins of the IC that read the output of the converter. down and up are only evidence
 * for the supply of the switched current: a pin that measures the input also reads one of these
 * nets. So the pins come only from the nets that are proven to be the output. */
static Feedback find_feedback(const CpRcCircuit *c, const SwitchNode *nodes, size_t count)
{
    static const Feedback none = {CP_BOARD_NONE, CP_BOARD_NONE, false, false, false, false};
    Feedback found = none;
    Feedback other = none;
    const uint32_t behind[2] = {nodes[0].out, nodes[0].far};
    const uint32_t supply[2] = {nodes[count - 1U].hot, nodes[count - 1U].second};
    uint32_t outputs[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    const bool two = (bool)(count > 1U);
    if (nodes[0].control == CP_BOARD_NONE) {
        return found;
    }
    const CpRcPinQuery query = feedback_query(c, &nodes[0]);
    const bool known = find_output(c, nodes, count, outputs);
    if (known) {
        (void)read_output(c, &query, two, outputs, &found);
    }
    found.known = known;
    found.down = read_output(c, &query, two, behind, &other);
    found.up = (bool)(!found.down && supply[0] != CP_BOARD_NONE && read_output(c, &query, two, supply, &other));
    return found;
}

/* What the proof of a converter found. The loops are those of each switch node, and after each
 * the one with its second supply. */
typedef struct {
    PowerLoop loops[4];
    Feedback feedback;
} ConverterProof;

/* Prove a loop and record its pads, or say if its supply has capacitors only to another ground. */
static bool prove_loop(CpRcCircuit *c, const SwitchNode *node, const PowerLoop *loop, uint32_t number)
{
    if (knows_loop(c, node, loop)) {
        prove_pads(c, node, loop, number);
        return true;
    }
    if (loop->ground != CP_BOARD_NONE && loop->cap == CP_BOARD_NONE) {
        cp_rc_match_lacks(c, CP_RC_PROOF_LOOP, "The switched current returns to $1, but no capacitor connects its supply to this net.",
                          cp_rc_item_net(loop->ground));
    }
    return false;
}

/* Prove the loops of all switch nodes. */
static bool prove_loops(CpRcCircuit *c, const SwitchNode *nodes, size_t count, ConverterProof *proof)
{
    bool proven = true;
    for (size_t i = 0U; i < count; ++i) {
        const SwitchNode other = second_output(&nodes[i]);
        const uint32_t number = (uint32_t)i * 2U;
        proof->loops[number] = find_loop(c, &nodes[i]);
        proof->loops[number + 1U] = find_loop(c, &other);
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_SWITCH + (uint32_t)i, cp_rc_item_net(nodes[i].sw));
        proven = (bool)(proven && prove_loop(c, &nodes[i], &proof->loops[number], number)
                        && (nodes[i].second == CP_BOARD_NONE
                            || prove_loop(c, &other, &proof->loops[number + 1U], number + 1U)));
    }
    return proven;
}

/* mark_returns does not look at a transistor with too many pads. */
static void crowded_parts(CpRcCircuit *c, const uint32_t *parts, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_rc_part_of(c, parts[i])->pad_count > (uint32_t)LINE_PADS) {
            c->r->crowded_part = parts[i];
        }
    }
}

/* If a net or a part has too many pads, the rules did not examine all of them. */
static void crowd_lacks(CpRcCircuit *c)
{
    if (c->r->crowded_net != CP_BOARD_NONE) {
        cp_rc_match_lacks(c, UINT32_MAX, "$1 has more than 256 pads, and the rules did not examine all of them.",
                          cp_rc_item_net(c->r->crowded_net));
    } else if (c->r->crowded_part != CP_BOARD_NONE) {
        cp_rc_match_lacks(c, UINT32_MAX, "$1 has more pads or gates than the rules examine.",
                          cp_rc_item_part(c->r->crowded_part));
    }
}

/* Prove the conditions of the switch nodes. Return true for a certain match. */
static bool prove_nodes(CpRcCircuit *c, const SwitchNode *nodes, size_t count, bool bridge, ConverterProof *proof)
{
    const uint32_t power[8] = {nodes[0].hot, nodes[0].head, nodes[0].sw, nodes[0].out, nodes[0].far,
                               count > 1U ? nodes[1].hot : CP_BOARD_NONE, nodes[0].second,
                               count > 1U ? nodes[1].second : CP_BOARD_NONE};
    KnownSwitch all = {true, true};
    bool rail = true;
    uint32_t unknown = CP_BOARD_NONE;
    proof->feedback = find_feedback(c, nodes, count);
    const bool loop = prove_loops(c, nodes, count, proof);
    prove_current(c, power, (uint32_t)(sizeof power / sizeof power[0]));
    prove_feedback(c, &nodes[0], &proof->feedback);
    for (size_t i = 0U; i < count; ++i) {
        const SwitchNode *node = &nodes[i];
        KnownSwitch own = know_switches(c, node);
        all.ends = (bool)(all.ends && own.ends);
        all.driven = (bool)(all.driven && own.driven);
        rail = (bool)(rail && knows_rail(c, node, &proof->feedback, (bool)(count > 1U)));
        unknown = unknown == CP_BOARD_NONE ? unknown_part(c, node, bridge) : unknown;
        node_lacks(c, node);
        crowded_parts(c, node->parts, node->part_count);
    }
    if (unknown != CP_BOARD_NONE) {
        cp_rc_match_lacks(c, CP_RC_PROOF_NET, "The rules cannot explain $1 at the switch net.", cp_rc_item_part(unknown));
    }
    cp_rc_match_prove(c, CP_RC_PROOF_ELEMENTS, all.ends);
    cp_rc_match_prove(c, CP_RC_PROOF_NET, (bool)(unknown == CP_BOARD_NONE));
    cp_rc_match_prove(c, CP_RC_PROOF_CONTROL, (bool)(all.driven && (!bridge || bridge_switches(c, nodes))));
    cp_rc_match_prove(c, CP_RC_PROOF_RAIL, rail);
    cp_rc_match_prove(c, CP_RC_PROOF_LOOP, loop);
    const bool inverting = (bool)(cp_rc_net_class(c, nodes[0].out) == CP_RC_NET_GROUND);
    if (inverting && !is_inverting(c, &nodes[0])) {
        cp_rc_match_lacks(c, CP_RC_PROOF_OUTPUT, "Nothing shows the negative output of a converter at $1.",
                          cp_rc_item_net(nodes[0].sw));
    }
    const CpRcList list = inverting ? CP_RC_LIST_INVERTING : CP_RC_LIST_CONVERTER;
    crowd_lacks(c);
    return cp_rc_match_certain(c, bridge ? CP_RC_LIST_BRIDGE : list);
}

/* A converter has one switch node, or two at the ends of one inductor. */
static void propose_converter(CpRcCircuit *c, const SwitchNode *nodes, uint32_t count, const ConverterProof *proof)
{
    for (uint32_t i = 0U; i < count; ++i) {
        const SwitchNode other = second_output(&nodes[i]);
        propose_loop(c, &nodes[i], &proof->loops[(size_t)i * 2U], i * 2U);
        cp_rc_draft_begin(c);
        cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_SWITCH + i);
        cp_rc_draft_propose(c, CP_OBL_SWITCHING_NODE_AREA,
                            "The switch node has a small copper area.");
        if (nodes[i].second != CP_BOARD_NONE) {
            /* The loop of the second output, for example that of a second diode. */
            propose_loop(c, &other, &proof->loops[((size_t)i * 2U) + 1U], (i * 2U) + 1U);
            propose_current(c, 6U + i, 1U);
        }
    }
    propose_feedback(c, &nodes[0], &proof->feedback, count);
    propose_current(c, 0U, 6U);
    for (uint32_t i = 0U; i < count; ++i) {
        c->r->chips[nodes[i].sw] |= CP_RC_SWITCHED;
    }
}

/* A current-mode controller can measure at a resistor behind the inductor. */
static void find_output_shunt(const CpRcCircuit *c, SwitchNode *node)
{
    uint32_t supply = CP_BOARD_NONE;
    uint32_t part = output_side(c, node->far) ? CP_BOARD_NONE : supply_shunt(c, node->far, &supply);
    if (part != CP_BOARD_NONE && supply != node->sw) {
        node->series = part;
        node->out = supply;
    }
}

/* Look at the inductor from its two ends. nodes[0] receives the switch node. If
 * the two ends are switch nodes of one IC, nodes[1] receives the second one:
 * the node of the output, which has the higher number. Return the count. */
static size_t read_nodes(CpRcCircuit *c, uint32_t part, SwitchNode nodes[2], unsigned *judged)
{
    const uint32_t *ends = c->r->parts[part].ends;
    unsigned scores[2] = {0U, 0U};
    for (size_t side = 0U; side < 2U; ++side) {
        nothing_crowded(c);
        nodes[side] = empty_node;
        nodes[side].inductor = part;
        nodes[side].sw = ends[side];
        nodes[side].out = ends[1U - side];
        nodes[side].far = ends[1U - side];
        find_output_shunt(c, &nodes[side]);
        scores[side] = look_at_node(c, &nodes[side]) ? judge_node(c, &nodes[side]) : 0U;
        nodes[side].crowded_net = c->r->crowded_net;
        nodes[side].crowded_part = c->r->crowded_part;
    }
    bool both = (bool)(scores[0] == 2U && scores[1] == 2U && nodes[0].chip == nodes[1].chip
                       && second_node(c, &nodes[0]) && second_node(c, &nodes[1]));
    bool later = nodes[0].channel == nodes[1].channel ? (bool)(nodes[1].pin < nodes[0].pin)
        : (bool)(nodes[1].channel < nodes[0].channel);
    if (scores[1] > scores[0] || (both && later)) {
        SwitchNode first = nodes[1];
        nodes[1] = nodes[0];
        nodes[0] = first;
    }
    *judged = scores[0] > scores[1] ? scores[0] : scores[1];
    c->r->crowded_net = nodes[both && nodes[0].crowded_net == CP_BOARD_NONE ? 1 : 0].crowded_net;
    c->r->crowded_part = nodes[both && nodes[0].crowded_part == CP_BOARD_NONE ? 1 : 0].crowded_part;
    return both ? 2U : 1U;
}

/* Say why a converter is only possible. */
static void possible_converter(CpRcCircuit *c, const SwitchNode *best)
{
    static const uint32_t all = UINT32_MAX;
    if (best->pin != CP_BOARD_NONE) {
        cp_rc_match_lacks(c, all, "$1 has no capacitor to ground.", cp_rc_item_net(best->out));
    } else if (best->loose != CP_BOARD_NONE) {
        cp_rc_match_lacks(c, all, "$1 has no pin name, so nothing shows that it is a switch pin.",
                            cp_rc_item_pad(best->loose));
    } else if (best->other != CP_BOARD_NONE || best->output != CP_BOARD_NONE) {
        uint32_t pad = best->other != CP_BOARD_NONE ? best->other : best->output;
        cp_rc_match_lacks(c, all, "The name of $1 does not say that it is a switch pin.",
                            cp_rc_item_pad(pad));
    } else {
        size_t i = 0U;
        while (i + 1U < best->part_count
               && cp_rc_class_of(c, best->parts[i]) != CP_RC_PART_TRANSISTOR) {
            i++;
        }
        cp_rc_match_lacks(c, all, "The names do not show that the IC of a converter drives $1, so $1 can switch a load.",
                            cp_rc_item_part(best->parts[i]));
    }
}

static void check_inductor(CpRcCircuit *c, uint32_t part)
{
    SwitchNode nodes[2] = {empty_node, empty_node};
    ConverterProof proof;
    unsigned score = 0U;
    size_t count = read_nodes(c, part, nodes, &score);
    const SwitchNode *best = &nodes[0];
    if (score == 0U) {
        return;
    }
    find_hot_net(c, &nodes[0], (bool)(count > 1U));
    if (count > 1U) {
        find_hot_output(c, &nodes[1]);
    }
    if (best->control == CP_BOARD_NONE) {
        find_controller(c, &nodes[0]);
    }
    uint32_t owner = best->chip != CP_BOARD_NONE ? best->chip : best->inductor;
    if (!cp_rc_match_begin(c, CP_RECOG_CONVERTER, owner, best->sw)) {
        return;
    }
    converter_facts(c, best);
    for (size_t i = 0U; i < 2U && count > 1U && i < nodes[1].part_count; ++i) {
        cp_rc_match_fact(c, "$1 switches $2.", cp_rc_item_part(nodes[1].parts[i]),
                         cp_rc_item_net(nodes[1].sw), cp_rc_item_none());
    }
    if (score == 1U) {
        possible_converter(c, best);
    }
    cp_rc_match_prove(c, CP_RC_PROOF_SWITCH, true); /* The score is 2, or a sentence says why not. */
    cp_rc_match_prove(c, CP_RC_PROOF_OUTPUT, (bool)(output_side(c, best->out) || count > 1U));
    if (prove_nodes(c, nodes, count, false, &proof)) {
        propose_converter(c, nodes, (uint32_t)count, &proof);
    }
}

/* True if a match has this net as its main net. */
static bool has_match(const CpRcCircuit *c, uint32_t net)
{
    for (size_t i = 0U; i < c->r->match_count && net != CP_BOARD_NONE; ++i) {
        c->r->steps++;
        if (c->r->matches[i].net == net) {
            return true;
        }
    }
    return false;
}

/* True if a converter of this run has the switch net, also at the other end of
 * its inductor. */
static bool has_converter(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    bool found = has_match(c, net);
    for (uint32_t k = 0U; k < pads && !found; ++k) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, k))->footprint;
        found = (bool)(cp_rc_class_of(c, part) == CP_RC_PART_INDUCTOR
                       && has_match(c, cp_rc_part_across(c, part, net)));
    }
    return found;
}

/* True if a transistor has its drain at the rail and its source at the switch
 * net. If the rail has not the name of a supply, this shows a half bridge: the two
 * transistors that protect a battery have a common drain. */
static bool source_follows(const CpRcCircuit *c, const SwitchNode *node)
{
    for (size_t i = 0U; i < node->part_count && node->rail != CP_BOARD_NONE; ++i) {
        const CpBoardFootprint *fp = cp_rc_part_of(c, node->parts[i]);
        unsigned char source = 0U;
        unsigned char drain = 0U;
        for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
            uint32_t net = cp_rc_pad_of(c, pad)->net;
            source |= net == node->sw ? c->r->roles[pad].source : 0U;
            drain |= net == node->rail ? c->r->roles[pad].drain : 0U;
        }
        if ((source & drain) != 0U) {
            return true;
        }
    }
    return false;
}

/* A half bridge without an inductor drives a motor or another load through a
 * connector. Its supply has the same loop with the switched current. */
static void check_bridge(CpRcCircuit *c, uint32_t net)
{
    SwitchNode node = empty_node;
    ConverterProof proof;
    uint32_t pads = cp_rc_net_pads(c, net);
    node.sw = net;
    nothing_crowded(c);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        if (cp_rc_class_of(c, part) == CP_RC_PART_TRANSISTOR && cp_rc_carries_current(c, pad)
            && cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, 0U) != CP_BOARD_NONE) {
            add_switch_part(c, &node, part);
        }
    }
    /* The rail has a capacitor to ground. */
    if (!node.low_side || (cp_rc_net_class(c, node.rail) != CP_RC_NET_SUPPLY && !source_follows(c, &node))
        || has_converter(c, net) || !can_switch(c, &node) || !both_switch(c, &node)
        || !cp_rc_match_begin(c, CP_RECOG_CONVERTER, CP_BOARD_NONE, net)) {
        return;
    }
    node.hot = node.rail;
    if (node.many != CP_BOARD_NONE) {
        cp_rc_match_fact(c, "$1 has several gates, and it connects to $2.", cp_rc_item_part(node.many),
                         cp_rc_item_net(net), cp_rc_item_none());
        (void)prove_nodes(c, &node, 1U, true, &proof);
        return;
    }
    for (size_t i = 0U; i < node.part_count && i < 2U; ++i) {
        cp_rc_match_fact(c, "$1 switches $2.", cp_rc_item_part(node.parts[i]), cp_rc_item_net(net),
                         cp_rc_item_none());
    }
    cp_rc_match_fact(c, "They are a half bridge from $1 to ground.", cp_rc_item_net(node.rail),
                     cp_rc_item_none(), cp_rc_item_none());
    if (prove_nodes(c, &node, 1U, true, &proof)) {
        propose_converter(c, &node, 1U, &proof);
    }
}

void cp_rc_find_converters(CpRcCircuit *c)
{
    mark_returns(c);
    for (uint32_t n = 0U; n < c->board->counts.footprints && !c->failed; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        if (cp_rc_class_of(c, part) == CP_RC_PART_INDUCTOR
            && c->r->parts[part].ends[0] != CP_BOARD_NONE) {
            check_inductor(c, part);
        }
    }
    for (uint32_t n = 0U; n < c->board->net_count && !c->failed; ++n) {
        uint32_t net = cp_rc_net_at(c, n);
        if (cp_rc_net_real(c, net) && cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL
            && (cp_rc_net_capacitors(c, net) == 0U || driver_returns(c, net))) {
            check_bridge(c, net);
        }
    }
}

/* ---- Gate drivers ------------------------------------------------------ */

typedef struct {
    uint32_t gate;   /* The gate pad of the transistor. */
    uint32_t output; /* The pin of the driver. */
    uint32_t series; /* The gate resistor, or CP_BOARD_NONE. */
} GateDrive;

/* True if a resistor of at most 1 ohm connects the net to a supply. */
static bool shunt_to_supply(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR && cp_rc_low_value(c, part)
            && cp_rc_net_class(c, cp_rc_part_across(c, part, net)) == CP_RC_NET_SUPPLY) {
            return true;
        }
    }
    return false;
}

/* True if another transistor with the same gate net has the same source, but
 * another drain, and only the two transistors are on the source net. Such a pair
 * is a switch that blocks both directions. */
static bool back_to_back(const CpRcCircuit *c, const GateDrive *drive, const uint32_t pads[2])
{
    uint32_t gates = cp_rc_pad_of(c, drive->gate)->net;
    if (pads[0] == CP_BOARD_NONE || pads[1] == CP_BOARD_NONE) {
        return false;
    }
    const uint32_t count = few_pads(c, gates);
    const uint32_t own[2] = {cp_rc_pad_of(c, pads[0])->net, cp_rc_pad_of(c, pads[1])->net};
    for (uint32_t i = 0U; i < count; ++i) {
        uint32_t gate = cp_rc_net_pad(c, gates, i);
        if (gate == drive->gate || !is_gate(c, gate)) {
            continue;
        }
        uint32_t source = gate_partner(c, gate, (uint32_t)CP_RC_PIN_SOURCE);
        uint32_t drain = gate_partner(c, gate, (uint32_t)CP_RC_PIN_DRAIN);
        bool sources = (bool)(source != CP_BOARD_NONE && cp_rc_pad_of(c, source)->net == own[0]);
        bool drains = (bool)(drain != CP_BOARD_NONE && cp_rc_pad_of(c, drain)->net == own[1]);
        uint32_t common = sources ? own[0] : own[1];
        if (sources != drains && cp_rc_net_class(c, common) == CP_RC_NET_SIGNAL
            && cp_rc_net_capacitors(c, common) == 0U) {
            return true;
        }
    }
    return false;
}

/* True if the driver has no logic input and drives two transistors with one
 * source net, and nothing else takes current from this net. A controller that
 * protects a supply has such a pair, with a gate net for each transistor. */
static bool common_source(const CpRcCircuit *c, const GateDrive *drive, uint32_t source)
{
    uint32_t chip = cp_rc_pad_of(c, drive->output)->footprint;
    uint32_t net = source == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, source)->net;
    if (!cp_rc_net_real(c, net) || cp_rc_net_class(c, net) != CP_RC_NET_SIGNAL
        || cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_DRIVE_IN, 0U) != CP_BOARD_NONE) {
        return false;
    }
    bool pair = false;
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        CpRcPartClass type = cp_rc_class_of(c, part);
        if (type != CP_RC_PART_TRANSISTOR && part != chip) {
            return false;
        }
        if (type != CP_RC_PART_TRANSISTOR || part == cp_rc_pad_of(c, source)->footprint) {
            continue;
        }
        uint32_t gate = gate_at(c, part, net, 0U);
        if ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_SOURCE) == 0U || gate == CP_BOARD_NONE
            || cp_rc_part_pad_on(c, chip, cp_rc_pad_of(c, gate)->net) == CP_BOARD_NONE) {
            return false;
        }
        pair = true;
    }
    return pair;
}

/* True if the net is the output of a load switch and does not switch: it has a
 * capacitor to ground, the IC measures its voltage, or the IC cannot drive fast. */
static bool is_steady(const CpRcCircuit *c, const GateDrive *drive, uint32_t net)
{
    const uint32_t nets[2] = {net, net};
    uint32_t chip = cp_rc_pad_of(c, drive->output)->footprint;
    return (bool)(cp_rc_net_real(c, net) && !driver_returns(c, net)
                  && (cp_rc_net_capacitors(c, net) > 0U || measures(c, chip, nets, true)
                      || drives_slowly(c, chip, drive->gate, net)));
}

/* A transistor between two supplies is a load switch. Its gate is slow. One end
 * can have a shunt, and the net of the output can have any name. */
static bool is_load_switch(const CpRcCircuit *c, const GateDrive *drive)
{
    const uint32_t pads[2] = {gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_SOURCE),
                              gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_DRAIN)};
    size_t supplies = 0U;
    size_t loads = 0U;
    if (back_to_back(c, drive, pads) || common_source(c, drive, pads[0])
        || across_driver(c, cp_rc_pad_of(c, drive->output)->footprint, pads)) {
        return true;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        uint32_t net = pads[i] == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, pads[i])->net;
        CpRcNetClass type = cp_rc_net_class(c, net);
        if (type == CP_RC_NET_SIGNAL && is_rectified(c, net)) {
            return true;
        }
        if (type == CP_RC_NET_SUPPLY || (type == CP_RC_NET_SIGNAL && shunt_to_supply(c, net))) {
            supplies++;
        } else if (type == CP_RC_NET_SIGNAL && is_steady(c, drive, net)) {
            loads++;
        }
    }
    return (bool)(supplies + loads == 2U && supplies > 0U);
}

/* A driver can have one output to switch on and another one to switch off, each
 * with its own resistor. Find the other one. */
static bool find_other_output(const CpRcCircuit *c, const GateDrive *drive, GateDrive *other)
{
    uint32_t net = cp_rc_pad_of(c, drive->gate)->net;
    uint32_t chip = cp_rc_pad_of(c, drive->output)->footprint;
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        uint32_t next = cp_rc_across_resistor(c, part, net);
        uint32_t pin = next == CP_BOARD_NONE || next == cp_rc_pad_of(c, drive->output)->net
            ? CP_BOARD_NONE : cp_rc_part_pad_on(c, chip, next);
        if (pin != CP_BOARD_NONE && (cp_rc_pad_bits(c, pin) & drive_pins) != 0U) {
            other->gate = drive->gate;
            other->output = pin;
            other->series = part;
            return true;
        }
    }
    return false;
}

/* The return pin "VS" or "HS" of a high-side output, also if its transistor is at
 * ground: "COM" is then the return of the other output. */
static uint32_t high_return(const CpRcCircuit *c, const GateDrive *drive, uint32_t net)
{
    char name[CP_NAME_CAP];
    uint32_t chip = cp_rc_pad_of(c, drive->output)->footprint;
    const CpBoardFootprint *fp = cp_rc_part_of(c, chip);
    char channel = cp_rc_pin_channel(c, drive->output, drive_pins);
    cp_rc_pad_function(c, drive->output, name);
    bool high = cp_rc_name_has(name, cp_rc_high_outputs);
    for (uint32_t i = 0U; high && i < fp->pad_count; ++i) {
        uint32_t pad = fp->first_pad + i;
        cp_rc_pad_function(c, pad, name);
        if (cp_rc_pad_of(c, pad)->net == net && cp_rc_name_has(name, cp_rc_high_returns)
            && cp_rc_pin_channel(c, pad, (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_SWITCH)
                == channel) {
            return pad;
        }
    }
    return CP_BOARD_NONE;
}

/* A source pin for the driver whose name does not show it: the driver has its return
 * there, and it has no pin on the net of the power source. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t return_pad(const CpRcCircuit *c, uint32_t chip, uint32_t power)
{
    uint32_t part = cp_rc_pad_of(c, power)->footprint;
    const CpBoardFootprint *driver = cp_rc_part_of(c, chip);
    uint32_t source = cp_rc_pad_of(c, power)->net;
    if (!c->r->parts[part].gated || cp_rc_part_pad_on(c, chip, source) != CP_BOARD_NONE
        || cp_rc_net_class(c, source) == CP_RC_NET_SUPPLY) {
        return CP_BOARD_NONE;
    }
    /* With a shunt at the source, a pin "SENSE" at ground is no return. */
    uint32_t named = ground_shunt(c, source) == CP_BOARD_NONE ? UINT32_MAX
        : (uint32_t)CP_RC_PIN_SOURCE | (uint32_t)CP_RC_PIN_DRIVER_SOURCE;
    bool several = c->r->parts[part].several;
    for (uint32_t i = 0U; i < driver->pad_count; ++i) {
        uint32_t back = driver->first_pad + i;
        bool returns = (bool)((cp_rc_pad_bits(c, back)
                               & ((uint32_t)CP_RC_PIN_GROUND | (uint32_t)CP_RC_PIN_SWITCH)) != 0U
                              || cp_rc_is_high_return(c, back));
        uint32_t pad = returns ? cp_rc_part_pad_on(c, part, cp_rc_pad_of(c, back)->net) : CP_BOARD_NONE;
        if (pad != CP_BOARD_NONE && is_beside(c, power, pad, several)
            && (named == UINT32_MAX || (cp_rc_pad_bits(c, pad) & named) != 0U)) {
            return pad;
        }
    }
    return CP_BOARD_NONE;
}

/* The pad of the transistor where the gate current returns: the source pin for the
 * driver, if the transistor has one with a connection. If the driver connects only
 * to the other source pin, this is the return. */
static uint32_t gate_source(const CpRcCircuit *c, const GateDrive *drive)
{
    uint32_t chip = cp_rc_pad_of(c, drive->output)->footprint;
    uint32_t own = gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_DRIVER_SOURCE);
    uint32_t power = gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_SOURCE);
    if (own == CP_BOARD_NONE || !cp_rc_net_real(c, cp_rc_pad_of(c, own)->net)) {
        own = power == CP_BOARD_NONE ? CP_BOARD_NONE : return_pad(c, chip, power);
        return own == CP_BOARD_NONE ? power : own;
    }
    bool other = (bool)(power != CP_BOARD_NONE
                        && cp_rc_part_pad_on(c, chip, cp_rc_pad_of(c, own)->net) == CP_BOARD_NONE
                        && cp_rc_part_pad_on(c, chip, cp_rc_pad_of(c, power)->net) != CP_BOARD_NONE);
    return other ? power : own;
}

/* True if the pin is the supply of this output: the driver has only one supply net, or the
 * two pins have the same channel, such as "OUTB" and "VDDB". */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool supplies_output(const CpRcCircuit *c, uint32_t output, uint32_t pad)
{
    static const uint32_t supplies = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    char channel = cp_rc_pin_channel(c, output, drive_pins);
    return (bool)((channel != '\0' && cp_rc_pin_channel(c, pad, supplies) == channel)
                  || !several_nets(c, cp_rc_pad_of(c, pad)->footprint, (uint32_t)CP_RC_PIN_SUPPLY));
}

/* True for a pin where the current of a high output returns. */
static bool is_high_pin(const CpRcCircuit *c, uint32_t pad)
{
    return (bool)((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_SWITCH) != 0U || cp_rc_is_high_return(c, pad));
}

/* True for a pin whose name shows that the current of an output returns there. */
static bool is_return_pin(const CpRcCircuit *c, uint32_t pad)
{
    return (bool)((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GROUND) != 0U || is_high_pin(c, pad)
                  || is_floating_ground(c, pad));
}

/* True if the two pins of a driver do not have two different channels. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool same_channel(const CpRcCircuit *c, uint32_t output, uint32_t pad)
{
    static const uint32_t others = (uint32_t)CP_RC_PIN_GROUND | (uint32_t)CP_RC_PIN_SWITCH
        | (uint32_t)CP_RC_PIN_SUPPLY;
    char own = cp_rc_pin_channel(c, output, drive_pins);
    char other = cp_rc_pin_channel(c, pad, others);
    return (bool)(own == '\0' || other == '\0' || own == other);
}

/* True if the output is for the high transistor and the driver has a pin for its return on
 * a net that switches. Then its current does not return at a ground or supply pin. */
static bool returns_high(const CpRcCircuit *c, uint32_t output)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, output)->footprint);
    char name[CP_NAME_CAP];
    cp_rc_pad_function(c, output, name);
    if (!cp_rc_name_has(name, cp_rc_high_outputs)) {
        return false;
    }
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (is_high_pin(c, pad) && same_channel(c, output, pad) && cp_rc_net_real(c, net)
            && cp_rc_net_class(c, net) != CP_RC_NET_SUPPLY) {
            return true;
        }
    }
    return false;
}

/* True if the current of the output can return at this pin of the driver. An input or
 * another output is no return. A supply is one only for a transistor at the supply. The
 * output for the high transistor returns at a pin such as "VS", and the output for the low
 * transistor at a ground pin. A pin with an unknown name can be the return. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool can_return(const CpRcCircuit *c, uint32_t output, uint32_t back)
{
    static const uint32_t signals = (uint32_t)CP_RC_PIN_DRIVE | (uint32_t)CP_RC_PIN_DRIVE_IN
        | (uint32_t)CP_RC_PIN_DRIVE_WEAK | (uint32_t)CP_RC_PIN_POWER_OUT;
    static const uint32_t supplies = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    char name[CP_NAME_CAP];
    uint32_t bits = cp_rc_pad_bits(c, back);
    cp_rc_pad_function(c, back, name);
    if (!same_channel(c, output, back) || cp_rc_name_has(name, cp_rc_high_supplies)) {
        return false;
    }
    if (is_high_pin(c, back)) {
        cp_rc_pad_function(c, output, name);
        return !cp_rc_name_has(name, low_outputs);
    }
    if ((bits & (uint32_t)CP_RC_PIN_GROUND) != 0U) {
        return !returns_high(c, output);
    }
    if ((bits & supplies) != 0U) {
        return (bool)(cp_rc_net_class(c, cp_rc_pad_of(c, back)->net) == CP_RC_NET_SUPPLY
                      && supplies_output(c, output, back) && !returns_high(c, output));
    }
    return (bool)((bits & signals) == 0U && !is_signal(c, back));
}

/* True if the driver has a return pin for this output on the net. */
static bool returns_at(const CpRcCircuit *c, const GateDrive *drive, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, drive->output)->footprint);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if (cp_rc_pad_of(c, pad)->net == net && is_return_pin(c, pad) && can_return(c, drive->output, pad)) {
            return true;
        }
    }
    return false;
}

/* True if the driver has a return pin at a pin of the transistor package whose name says
 * nothing. It can be the source pin for the driver. */
static bool returns_unnamed(const CpRcCircuit *c, const GateDrive *drive, uint32_t source)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, drive->gate)->footprint);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        CpRecogRoles own = c->r->roles[pad];
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        bool named = (bool)(cp_rc_is_other_pin(c, pad) || cp_rc_roles_known(own) || own.gate != 0U || own.driver != 0U
                            || (cp_rc_pad_bits(c, pad) & ~(uint32_t)CP_RC_PIN_DRIVER_SOURCE) != 0U);
        if (!named && cp_rc_net_real(c, net) && net != source && returns_at(c, drive, net)) {
            return true;
        }
    }
    return false;
}

/* The pin of the driver where the gate current returns, or CP_BOARD_NONE. source is the
 * net of the source. The current can also return through a sense resistor and ground: then
 * shunt receives the resistor. */
static uint32_t find_return(const CpRcCircuit *c, const GateDrive *drive, uint32_t source, uint32_t *shunt)
{
    CpRcPinQuery query = {cp_rc_pad_of(c, drive->output)->footprint, source, false,
                          (uint32_t)CP_RC_PIN_GROUND | (uint32_t)CP_RC_PIN_SWITCH,
                          cp_rc_pin_channel(c, drive->output, drive_pins), drive->output};
    uint32_t back = cp_rc_net_real(c, source) ? high_return(c, drive, source) : CP_BOARD_NONE;
    *shunt = CP_BOARD_NONE;
    if (source == CP_BOARD_NONE) {
        return CP_BOARD_NONE;
    }
    back = back == CP_BOARD_NONE ? cp_rc_best_pin(c, &query) : back;
    if (back != CP_BOARD_NONE && can_return(c, drive->output, back)) {
        return back;
    }
    *shunt = cp_rc_net_real(c, source) ? ground_shunt(c, source) : CP_BOARD_NONE;
    if (*shunt == CP_BOARD_NONE) {
        return CP_BOARD_NONE;
    }
    query.net = cp_rc_part_across(c, *shunt, source);
    query.bits = (uint32_t)CP_RC_PIN_GROUND;
    back = cp_rc_best_pin(c, &query);
    return back != CP_BOARD_NONE && can_return(c, drive->output, back) ? back : CP_BOARD_NONE;
}

/* The loop of a gate current. */
typedef struct {
    uint32_t source; /* The pad of the transistor. */
    uint32_t net;    /* Its net. */
    uint32_t back;   /* The return pin of the driver. */
    uint32_t shunt;  /* A sense resistor between them, or CP_BOARD_NONE. */
} GateLoop;

static GateLoop find_gate_loop(const CpRcCircuit *c, const GateDrive *drive)
{
    GateLoop loop = {CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE};
    loop.source = gate_source(c, drive);
    loop.net = loop.source == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, loop.source)->net;
    loop.back = find_return(c, drive, loop.net, &loop.shunt);
    return loop;
}

/* True if the supply of the output agrees with its return: a supply pin of the driver has a
 * capacitor to the return net, or the return is ground and the pin is on a supply. The
 * output for a P transistor returns at the supply pin itself. */
static bool knows_supply(const CpRcCircuit *c, const GateDrive *drive, uint32_t back)
{
    static const uint32_t supplies = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, drive->output)->footprint);
    uint32_t end = back == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, back)->net;
    char name[CP_NAME_CAP];
    if (back == CP_BOARD_NONE || !is_return_pin(c, back)) {
        return (bool)(back != CP_BOARD_NONE && (cp_rc_pad_bits(c, back) & supplies) != 0U
                      && cp_rc_net_capacitors(c, end) > 0U);
    }
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        cp_rc_pad_function(c, pad, name);
        bool supply = (bool)((cp_rc_pad_bits(c, pad) & supplies) != 0U || cp_rc_name_has(name, cp_rc_high_supplies));
        if (!supply || !cp_rc_net_real(c, net) || net == end || cp_rc_net_class(c, net) == CP_RC_NET_GROUND
            || !same_channel(c, drive->output, pad)) {
            continue;
        }
        bool ground = (bool)(cp_rc_net_class(c, end) == CP_RC_NET_GROUND
                             && cp_rc_net_class(c, net) == CP_RC_NET_SUPPLY);
        if (ground || has_capacitor(c, net, end)) {
            return true;
        }
    }
    return false;
}

/* True if the names prove the gate, the source and the drain of one transistor. */
static bool knows_transistor(const CpRcCircuit *c, uint32_t gate, const uint32_t pads[2])
{
    unsigned own = c->r->roles[gate].gate;
    if (pads[0] == CP_BOARD_NONE || pads[1] == CP_BOARD_NONE || own == 0U || (own & (own - 1U)) != 0U) {
        return false;
    }
    uint32_t source = cp_rc_pad_of(c, pads[0])->net;
    uint32_t drain = cp_rc_pad_of(c, pads[1])->net;
    return (bool)((c->r->roles[pads[0]].source & own) != 0U && (c->r->roles[pads[1]].drain & own) != 0U
                  && source != drain && cp_rc_net_real(c, source) && cp_rc_net_real(c, drain));
}

/* True if the transistor switches: one end is the switch net of a certain converter, or it
 * is a low transistor whose drain is a signal. A transistor between two other nets can be
 * in a power path: a load switch, an ideal diode or a protection. */
static bool knows_switching(const CpRcCircuit *c, const uint32_t nets[2])
{
    for (size_t i = 0U; i < 2U; ++i) {
        if (cp_rc_net_real(c, nets[i]) && (c->r->chips[nets[i]] & CP_RC_SWITCHED) != 0U) {
            return true;
        }
    }
    bool low = (bool)(cp_rc_net_class(c, nets[0]) == CP_RC_NET_GROUND
                      || (cp_rc_net_real(c, nets[0]) && ground_shunt(c, nets[0]) != CP_BOARD_NONE));
    return (bool)(low && cp_rc_net_class(c, nets[1]) == CP_RC_NET_SIGNAL && cp_rc_net_capacitors(c, nets[1]) == 0U);
}

/* Prove the conditions of a gate driver. Return true for a certain match. */
static void prove_gate(CpRcCircuit *c, const GateDrive *drive, const GateLoop *loop)
{
    uint32_t chip = cp_rc_pad_of(c, drive->output)->footprint;
    const uint32_t pads[2] = {gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_SOURCE),
                              gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_DRAIN)};
    const uint32_t nets[2] = {pads[0] == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, pads[0])->net,
                              pads[1] == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, pads[1])->net};
    static const uint32_t supplies = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    bool sure = (bool)(loop->back != CP_BOARD_NONE
                       && (is_return_pin(c, loop->back) || (cp_rc_pad_bits(c, loop->back) & supplies) != 0U));
    bool switches = knows_switching(c, nets);
    bool converter = (bool)(switches && cp_rc_net_class(c, nets[0]) != CP_RC_NET_GROUND
                            && cp_rc_net_real(c, nets[0]) && ground_shunt(c, nets[0]) == CP_BOARD_NONE);
    if (loop->source == CP_BOARD_NONE || returns_unnamed(c, drive, loop->net)) {
        cp_rc_match_lacks(c, CP_RC_PROOF_ELEMENTS | CP_RC_PROOF_RETURN | CP_RC_PROOF_SUPPLY,
                          "The pin names do not show the source for $1.", cp_rc_item_pad(drive->gate));
    } else if (!sure) {
        cp_rc_match_lacks(c, CP_RC_PROOF_RETURN | CP_RC_PROOF_SUPPLY, "The return pin of the driver for $1 was not found.",
                          cp_rc_item_pad(drive->gate));
    }
    converter = (bool)(converter || (cp_rc_net_real(c, nets[1]) && (c->r->chips[nets[1]] & CP_RC_SWITCHED) != 0U));
    cp_rc_match_prove(c, CP_RC_PROOF_DRIVE, is_driver(c, drive->output));
    cp_rc_match_prove(c, CP_RC_PROOF_ELEMENTS, knows_transistor(c, drive->gate, pads));
    cp_rc_match_prove(c, CP_RC_PROOF_INPUT, (bool)(converter || controls_supply(c, chip)
                                                   || has_signal_input(c, chip, nets[0], nets[1])));
    cp_rc_match_prove(c, CP_RC_PROOF_SUPPLY, knows_supply(c, drive, loop->back));
    cp_rc_match_prove(c, CP_RC_PROOF_RETURN, sure);
    cp_rc_match_prove(c, CP_RC_PROOF_SWITCHES, switches);
}

/* Record the pads of a gate loop in the order of the current. */
static void prove_gate_loop(CpRcCircuit *c, const GateDrive *drive, const GateLoop *loop, uint32_t number)
{
    const uint32_t output = cp_rc_pad_of(c, drive->output)->net;
    const uint32_t gate = cp_rc_pad_of(c, drive->gate)->net;
    const uint32_t ground = loop->shunt == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_part_across(c, loop->shunt, loop->net);
    const uint32_t pads[8] = {drive->output, pad_or_none(c, drive->series, output),
                              pad_or_none(c, drive->series, gate), drive->gate, loop->source,
                              pad_or_none(c, loop->shunt, loop->net), pad_or_none(c, loop->shunt, ground), loop->back};
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_LOOP + number, cp_rc_item_pad(pads[i]));
    }
}

/* Propose the obligations of a proven loop. */
static void propose_gate(CpRcCircuit *c, uint32_t number)
{
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_LOOP + number);
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_LOOP_LENGTH,
                        "The loop of the gate current is short.");
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_LOOP_LAYERS,
                        "The loop of the gate current uses few layers.");
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_GATE);
    cp_rc_draft_propose(c, CP_OBL_CURRENT_COPPER_WIDTH,
                        "The gate trace is wide enough for the gate current.");
    cp_rc_draft_propose(c, CP_OBL_CURRENT_DENSITY,
                        "No branch of the gate trace has too much current for its copper.");
}

static void gate_facts(CpRcCircuit *c, const GateDrive *drive)
{
    cp_rc_match_fact(c, "$1 has the pin name of a gate drive output.",
                     cp_rc_item_pad(drive->output), cp_rc_item_none(), cp_rc_item_none());
    if (drive->series == CP_BOARD_NONE) {
        cp_rc_match_fact(c, "It connects to the gate $1.", cp_rc_item_pad(drive->gate),
                         cp_rc_item_none(), cp_rc_item_none());
    } else {
        cp_rc_match_fact(c, "It connects to the gate $1 through $2.", cp_rc_item_pad(drive->gate),
                         cp_rc_item_part(drive->series), cp_rc_item_none());
    }
}

static void check_gate(CpRcCircuit *c, uint32_t gate)
{
    GateDrive drive = {gate, CP_BOARD_NONE, CP_BOARD_NONE};
    GateDrive other = drive;
    const uint32_t transistor = cp_rc_pad_of(c, gate)->footprint;
    nothing_crowded(c);
    uint32_t net = cp_rc_pad_of(c, gate)->net;
    if (cp_rc_net_class(c, net) != CP_RC_NET_SIGNAL) {
        return;
    }
    drive.output = cp_rc_chip_pin(c, net, drive_pins, CP_BOARD_NONE, &drive.series);
    if (drive.output == CP_BOARD_NONE || !is_driver(c, drive.output)
        || is_load_switch(c, &drive)
        || !cp_rc_match_begin(c, CP_RECOG_GATE_DRIVER, cp_rc_pad_of(c, drive.output)->footprint,
                              net)) {
        return;
    }
    const GateLoop loop = find_gate_loop(c, &drive);
    gate_facts(c, &drive);
    prove_gate(c, &drive, &loop);
    prove_gate_loop(c, &drive, &loop, 0U);
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_GATE, cp_rc_item_net(net));
    const bool two = find_other_output(c, &drive, &other);
    const GateLoop second = two ? find_gate_loop(c, &other) : loop;
    const bool known = (bool)(two && second.back == loop.back && second.source == loop.source
                              && is_driver(c, other.output) && knows_supply(c, &other, second.back));
    if (known) {
        prove_gate_loop(c, &other, &second, 1U);
    }
    crowded_parts(c, &transistor, 1U);
    crowd_lacks(c);
    if (!cp_rc_match_certain(c, CP_RC_LIST_GATE_DRIVER)) {
        return;
    }
    propose_gate(c, 0U);
    if (two) {
        if (known) {
            gate_facts(c, &other);
            propose_gate(c, 1U);
        } else {
            cp_rc_match_missing(c, "The return pin or the supply for $1 is not clear, so its loop has no obligation.",
                                cp_rc_item_pad(other.output));
        }
    }
}

/* Look at each gate of the transistor. A dual transistor has two gates. */
static void find_gates(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t last = CP_BOARD_NONE;
    unsigned char transistors = 0U;
    uint32_t gate = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, 0U);
    for (uint32_t i = 0U; i < fp->pad_count && gate != CP_BOARD_NONE; ++i) {
        uint32_t net = cp_rc_pad_of(c, gate)->net;
        if (net != last || c->r->roles[gate].gate != transistors) {
            check_gate(c, gate);
        }
        last = net;
        transistors = c->r->roles[gate].gate;
        gate = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, gate + 1U);
    }
}

void cp_rc_find_gate_drivers(CpRcCircuit *c)
{
    for (uint32_t n = 0U; n < c->board->counts.footprints && !c->failed; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        if (cp_rc_class_of(c, part) == CP_RC_PART_TRANSISTOR) {
            find_gates(c, part);
        }
    }
}

/* ---- Sense resistors --------------------------------------------------- */

/* A sense resistor. Its sense lines go to ends, and current is the other net at
 * each end if the part has its own pins for the sense lines. */
typedef struct {
    CpRcMeasureQuery query;
    uint32_t current[2];
    bool all_pads;    /* Nothing shows which pads are for the sense lines. */
    uint32_t proven;  /* The ICs whose pins are proven. */
} Sense;

/* The area of the smallest pad of the part on the net. equal is false if another
 * pad on it is larger. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint64_t smallest_pad(const CpRcCircuit *c, uint32_t part, uint32_t net, bool *equal)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint64_t smallest = UINT64_MAX;
    uint64_t largest = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if (cp_rc_pad_of(c, pad)->net == net) {
            uint64_t area = cp_rc_pad_area(c, pad);
            smallest = area < smallest ? area : smallest;
            largest = area > largest ? area : largest;
        }
    }
    *equal = (bool)(smallest == largest);
    return smallest;
}

/* Record the pads at one end where a sense line can start. A resistor with four
 * pads has small pads for the sense lines. If all pads of the end are equal,
 * record all of them and return true. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool prove_sense_pads(CpRcCircuit *c, uint32_t part, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    bool equal = true;
    size_t count = 0U;
    uint64_t smallest = smallest_pad(c, part, net, &equal);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if (cp_rc_pad_of(c, pad)->net == net && cp_rc_pad_area(c, pad) == smallest) {
            cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PAD, cp_rc_item_pad(pad));
            count++;
        }
    }
    return (bool)(count > 1U && equal);
}

/* Propose the obligations of the sense lines to the IC with this number. */
static void propose_sense(CpRcCircuit *c, const Sense *sense, uint32_t number)
{
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_PAD);
    if (sense->all_pads) {
        cp_rc_match_missing(c, "Nothing shows which pads of $1 are for the sense lines, so the obligations name all of them.",
                            cp_rc_item_part(sense->query.part));
    }
    cp_rc_draft_proven(c, CP_OBL_ROLE_SERVES, (uint32_t)CP_RC_SLOT_MONITOR + number);
    cp_rc_draft_propose(c, CP_OBL_SENSE_OFF_PAD_STARTS,
                        "Each sense line starts on the pad of the sense resistor.");
    cp_rc_draft_propose(c, CP_OBL_SENSE_UNPAIRED_LENGTH, "The sense lines run side by side.");
    cp_rc_draft_propose(c, CP_OBL_SENSE_PARTS_BETWEEN, "Nothing is between the sense lines.");
    propose_current(c, 0U, 2U);
}

/* An amplifier input is weaker evidence than a sense pin. A controller can also
 * measure from its sense pin to its supply pin, but not at a resistor with its
 * own pins for the sense lines. */
static CpRcMeasure find_monitor(const CpRcCircuit *c, CpRcMeasureQuery *query, bool own_pins,
                                uint32_t pins[2])
{
    static const uint32_t strong = (uint32_t)CP_RC_PIN_SENSE;
    static const uint32_t weak = (uint32_t)CP_RC_PIN_SENSE | (uint32_t)CP_RC_PIN_SENSE_WEAK;
    static const uint32_t supply = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    const uint32_t ways[4][2] = {{strong, strong}, {weak, weak}, {strong, supply},
                                 {supply, strong}};
    CpRcMeasure result = CP_RC_MEASURE_NONE;
    for (size_t i = 0U; i < (own_pins ? 2U : 4U) && result == CP_RC_MEASURE_NONE; ++i) {
        query->bits = ways[i][0];
        query->far_bits = ways[i][1];
        result = cp_rc_measured(c, query, pins);
    }
    return result;
}

static void monitor_facts(CpRcCircuit *c, const Sense *sense, const uint32_t pins[2])
{
    for (size_t i = 0U; i < 2U; ++i) {
        if (pins[i] != CP_BOARD_NONE) {
            cp_rc_match_fact(c, "$1 measures at $2.", cp_rc_item_pad(pins[i]),
                             cp_rc_item_net(sense->query.ends[i]), cp_rc_item_none());
        }
    }
}

/* Record the pins of one IC. */
static void prove_monitor(CpRcCircuit *c, Sense *sense, const uint32_t pins[2])
{
    for (size_t i = 0U; i < 2U; ++i) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_MONITOR + sense->proven, cp_rc_item_pad(pins[i]));
    }
    sense->proven++;
}

/* Two ICs can measure at one resistor, such as a controller and a monitor. */
static void add_other_monitors(CpRcCircuit *c, Sense *sense, const uint32_t pins[2], bool own_pins)
{
    CpRcMeasureQuery *query = &sense->query;
    uint32_t last[2] = {pins[0], pins[1]};
    CpRcMeasure result = CP_RC_MEASURE_FOUND;
    while (result == CP_RC_MEASURE_FOUND && query->monitor_count < (size_t)CP_RC_MONITORS) {
        uint32_t pin = last[0] != CP_BOARD_NONE ? last[0] : last[1];
        query->monitors[query->monitor_count] = cp_rc_pad_of(c, pin)->footprint;
        query->monitor_count++;
        result = find_monitor(c, query, own_pins, last);
        if (result == CP_RC_MEASURE_FOUND && query->monitor_count < (size_t)CP_RC_MONITORS) {
            monitor_facts(c, sense, last);
            prove_monitor(c, sense, last);
        }
    }
    if (result == CP_RC_MEASURE_FOUND) {
        cp_rc_match_missing(c, "More than four ICs measure at $1, and the obligations name only four.",
                            cp_rc_item_part(query->part));
    } else if (result != CP_RC_MEASURE_NONE) {
        cp_rc_match_missing(c, "Another IC at $1 has two pins with each name, so its sense pins are not known.",
                            cp_rc_item_part(query->part));
    }
}

static void sense_missing(CpRcCircuit *c, uint32_t part, CpRcMeasure sensed)
{
    if (sensed == CP_RC_MEASURE_ONE_END) {
        cp_rc_match_lacks(c, CP_RC_PROOF_ENDS, "The IC at $1 has two pins with each name, so the sense pin at ground is not known.",
                          cp_rc_item_part(part));
        return;
    }
    cp_rc_match_lacks(c, CP_RC_PROOF_ENDS, sensed == CP_RC_MEASURE_UNCLEAR
                            ? "The IC at $1 has two pins with each name, so the sense pins are not known."
                            : "No IC has sense or amplifier inputs at the two ends of $1.",
                        cp_rc_item_part(part));
}

/* The nets of a resistor with three or four nets: it has its own pins for the
 * sense lines. */
typedef struct {
    uint32_t nets[4];
    size_t count;
    bool two_pads[4]; /* The net is also at a pin for the current. */
} OwnPins;

static const OwnPins no_pins = {{CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE}, 0U,
                                {false, false, false, false}};

/* Return false for a part with another number of nets. */
static bool find_own_nets(const CpRcCircuit *c, uint32_t part, OwnPins *own)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    *own = no_pins;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        size_t at = 0U;
        while (at < own->count && at < 4U && own->nets[at] != net) {
            at++;
        }
        if (net == CP_BOARD_NONE || at >= 4U) {
            own->count += net == CP_BOARD_NONE ? 0U : 1U;
            continue;
        }
        own->two_pads[at] = (bool)(at < own->count);
        own->nets[at] = net;
        own->count += at < own->count ? 0U : 1U;
    }
    return (bool)(own->count == 3U || own->count == 4U);
}

/* The current goes through each net that has no sense line or two pads. */
static void find_current(const OwnPins *own, Sense *sense)
{
    size_t used = 0U;
    sense->current[0] = CP_BOARD_NONE;
    sense->current[1] = CP_BOARD_NONE;
    for (size_t i = 0U; i < own->count && used < 2U; ++i) {
        bool line = (bool)(own->nets[i] == sense->query.ends[0] || own->nets[i] == sense->query.ends[1]);
        if (!line || own->two_pads[i]) {
            sense->current[used] = own->nets[i];
            used++;
        }
    }
}

/* Find the two nets with an IC that measures. */
static CpRcMeasure find_own_pins(const CpRcCircuit *c, const OwnPins *own, Sense *sense,
                                 uint32_t pins[2])
{
    static const size_t pairs[6][2] = {{0U, 1U}, {0U, 2U}, {1U, 2U}, {0U, 3U}, {1U, 3U}, {2U, 3U}};
    for (size_t i = 0U; i < (own->count == 4U ? 6U : 3U); ++i) {
        sense->query.ends[0] = own->nets[pairs[i][0]];
        sense->query.ends[1] = own->nets[pairs[i][1]];
        CpRcMeasure result = find_monitor(c, &sense->query, true, pins);
        bool both = (bool)(pins[0] != CP_BOARD_NONE && pins[1] != CP_BOARD_NONE);
        if (result == CP_RC_MEASURE_FOUND && (both || own->count == 3U)) {
            find_current(own, sense);
            return result;
        }
    }
    return CP_RC_MEASURE_NONE;
}

static void check_sense(CpRcCircuit *c, uint32_t part)
{
    uint32_t pins[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    OwnPins own = no_pins;
    const uint32_t *ends = c->r->parts[part].ends;
    bool shunt = cp_rc_part_has(c, part, " SHUNT* ");
    bool low = cp_rc_low_value(c, part);
    bool own_pins = (bool)(ends[0] == CP_BOARD_NONE);
    Sense sense = {{part, {ends[0], ends[1]}, 0U, 0U, {0U, 0U, 0U, 0U}, 0U}, {ends[0], ends[1]}, false, 0U};
    if ((!low && !shunt) || (own_pins && !find_own_nets(c, part, &own))) {
        return;
    }
    CpRcMeasure sensed = own_pins ? find_own_pins(c, &own, &sense, pins)
        : find_monitor(c, &sense.query, false, pins);
    if (!cp_rc_match_begin(c, CP_RECOG_SENSE_RESISTOR, part, CP_BOARD_NONE)) {
        return;
    }
    cp_rc_match_fact(c, low ? "$1 has a value of at most 1 ohm." : "$1 has the name of a shunt.",
                     cp_rc_item_part(part), cp_rc_item_none(), cp_rc_item_none());
    if (own_pins) {
        cp_rc_match_fact(c, own.count == 4U ? "Its pins are on four nets." : "Its pins are on three nets.", cp_rc_item_none(), cp_rc_item_none(),
                         cp_rc_item_none());
    } else {
        cp_rc_match_fact(c, "It connects $1 and $2.", cp_rc_item_net(ends[0]),
                         cp_rc_item_net(ends[1]), cp_rc_item_none());
    }
    if (sensed != CP_RC_MEASURE_FOUND) {
        sense_missing(c, part, sensed);
    }
    if (sensed == CP_RC_MEASURE_FOUND || sensed == CP_RC_MEASURE_ONE_END) {
        monitor_facts(c, &sense, pins);
    }
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, (bool)(low || shunt));
    cp_rc_match_prove(c, CP_RC_PROOF_ENDS, (bool)(sensed == CP_RC_MEASURE_FOUND));
    if (sensed == CP_RC_MEASURE_FOUND) {
        const bool first = prove_sense_pads(c, part, sense.query.ends[0]);
        const bool second = prove_sense_pads(c, part, sense.query.ends[1]);
        sense.all_pads = (bool)(first || second);
        prove_monitor(c, &sense, pins);
        add_other_monitors(c, &sense, pins, own_pins);
        prove_current(c, sense.current, 2U);
    }
    if (!cp_rc_match_certain(c, CP_RC_LIST_SENSE_RESISTOR)) {
        return;
    }
    for (uint32_t i = 0U; i < sense.proven; ++i) {
        propose_sense(c, &sense, i);
    }
}

void cp_rc_find_sense(CpRcCircuit *c)
{
    for (uint32_t n = 0U; n < c->board->counts.footprints && !c->failed; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        if (cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR) {
            check_sense(c, part);
        }
    }
}

/* ---- Thermal pads ------------------------------------------------------ */

static bool numbered_smd(const CpRcCircuit *c, uint32_t pad)
{
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    return (bool)(item->type == CP_BOARD_PAD_SMD && item->number.len > 0U
                  && cp_rc_pad_area(c, pad) > 0U);
}

/* The largest pad, if it has factor times the area of each pad with another
 * number. beside receives the number of these other pads. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t largest_pad(const CpRcCircuit *c, uint32_t part, uint64_t factor, size_t *beside)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t end = fp->first_pad + fp->pad_count;
    uint32_t best = CP_BOARD_NONE;
    *beside = 0U;
    for (uint32_t pad = fp->first_pad; pad < end; ++pad) {
        if (numbered_smd(c, pad)
            && (best == CP_BOARD_NONE || cp_rc_pad_area(c, pad) > cp_rc_pad_area(c, best))) {
            best = pad;
        }
    }
    for (uint32_t pad = fp->first_pad; pad < end && best != CP_BOARD_NONE; ++pad) {
        if (!numbered_smd(c, pad)
            || cp_board_text_equal(c->board, cp_rc_pad_of(c, pad)->number,
                                   cp_rc_pad_of(c, best)->number)) {
            continue;
        }
        if (cp_rc_pad_area(c, best) / factor < cp_rc_pad_area(c, pad)) {
            return CP_BOARD_NONE;
        }
        (*beside)++;
    }
    return best;
}

/* True if other pads are on two opposite sides of the pad. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool between_pads(const CpRcCircuit *c, uint32_t part, uint32_t pad)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    CpBoardPoint center = cp_rc_pad_own(c, pad);
    bool left = false;
    bool right = false;
    bool above = false;
    bool below = false;
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        if (fp->first_pad + i == pad || !numbered_smd(c, fp->first_pad + i)) {
            continue;
        }
        CpBoardPoint at = cp_rc_pad_own(c, fp->first_pad + i);
        left = (bool)(left || (int64_t)at.x < (int64_t)center.x - 100000);
        right = (bool)(right || (int64_t)at.x > (int64_t)center.x + 100000);
        above = (bool)(above || (int64_t)at.y < (int64_t)center.y - 100000);
        below = (bool)(below || (int64_t)at.y > (int64_t)center.y + 100000);
    }
    return (bool)((left && right) || (above && below));
}

/* True for the switch net of a converter: a plane there radiates. */
static bool on_switch_node(const CpRcCircuit *c, uint32_t net)
{
    return (bool)(cp_rc_net_real(c, net) && (c->r->chips[net] & CP_RC_SWITCHED) != 0U);
}

static void check_thermal(CpRcCircuit *c, uint32_t part)
{
    char package[CP_NAME_CAP];
    size_t beside = 0U;
    cp_rc_part_package(c, part, package);
    bool tab = cp_rc_name_has(package, " TO DPAK* D2PAK* DDPAK* TABPIN* ");
    bool named = (bool)(tab || cp_rc_name_has(package, " 1EP* 2EP* EP* POWERPAD* ")
                        || cp_rc_name_contains(package, "EP"));
    uint32_t pad = largest_pad(c, part, tab ? (uint64_t)TAB_FACTOR : (uint64_t)AREA_FACTOR, &beside);
    if (pad == CP_BOARD_NONE || beside < (size_t)MIN_PADS_BESIDE) {
        return;
    }
    bool middle = (bool)(!tab && between_pads(c, part, pad));
    if ((!named && !middle) || !cp_rc_match_begin(c, CP_RECOG_THERMAL_PAD, part,
                                                  cp_rc_pad_of(c, pad)->net)) {
        return;
    }
    bool word = (bool)(tab || cp_rc_name_has(package, " 1EP* 2EP* EP* POWERPAD* "));
    CpRcItem item = cp_rc_item_pad(pad);
    cp_rc_match_fact(c, tab ? "$1 has at least two times the area of each other pad."
                            : "$1 has at least four times the area of each other pad.", item,
                     cp_rc_item_none(), cp_rc_item_none());
    if (middle) {
        cp_rc_match_fact(c, "It is between the other pads.", item, item, item);
    }
    if (named) {
        cp_rc_match_fact(c, "The footprint name says that it has a thermal pad or a tab.", item,
                         item, item);
    }
    cp_rc_match_prove(c, CP_RC_PROOF_SHAPE, true); /* largest_pad compared the areas. */
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, (bool)(middle || word));
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PAD, item);
    if (!cp_rc_match_certain(c, CP_RC_LIST_THERMAL_PAD)) {
        return;
    }
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_PAD);
    if (cp_rc_net_class(c, cp_rc_pad_of(c, pad)->net) == CP_RC_NET_SIGNAL
        && !on_switch_node(c, cp_rc_pad_of(c, pad)->net)) {
        cp_rc_match_missing(c, "$1 is not on ground or on a supply, so it has no obligation for a plane.", item);
    } else if (on_switch_node(c, cp_rc_pad_of(c, pad)->net)) {
        cp_rc_match_missing(c, "$1 is on a switch net, which must be small, so it has no obligation for a plane.",
                            item);
    } else {
        if (middle || tab) {
            cp_rc_draft_propose(c, CP_OBL_HEAT_PAD_VIAS, "The thermal pad has vias to a plane inside it.");
        }
        cp_rc_draft_propose(c, CP_OBL_HEAT_PLANE_CONTACT, "The thermal pad connects to a large plane area.");
    }
    cp_rc_draft_propose(c, CP_OBL_HEAT_COPPER_AREA, "The thermal pad has enough copper on its own layer.");
}

void cp_rc_find_thermal(CpRcCircuit *c)
{
    for (uint32_t n = 0U; n < c->board->counts.footprints && !c->failed; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        CpRcPartClass type = cp_rc_class_of(c, part);
        if (type == CP_RC_PART_IC || type == CP_RC_PART_TRANSISTOR || type == CP_RC_PART_DIODE
            || type == CP_RC_PART_LED) {
            check_thermal(c, part);
        }
    }
}

/* ---- Decoupling -------------------------------------------------------- */

/* A supply pin that a capacitor should serve. */
static bool supply_pin(const CpRcCircuit *c, uint32_t pad)
{
    char type[CP_NAME_CAP];
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    if (item->number.len == 0U || cp_rc_net_class(c, item->net) != CP_RC_NET_SUPPLY) {
        return false;
    }
    uint32_t bits = cp_rc_pad_bits(c, pad);
    if ((bits & (uint32_t)CP_RC_PIN_GROUND) != 0U) {
        return false;
    }
    cp_rc_circuit_upper(c, item->pin_type, type);
    return (bool)(cp_rc_name_starts(type, "POWER_IN")
                  || (bits & ((uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN)) != 0U);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t next_supply_pin(const CpRcCircuit *c, uint32_t part, uint32_t net, uint32_t first)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t end = fp->first_pad + fp->pad_count;
    for (uint32_t pad = first; pad < end; ++pad) {
        if ((net == CP_BOARD_NONE || cp_rc_pad_of(c, pad)->net == net) && supply_pin(c, pad)) {
            return pad;
        }
    }
    return CP_BOARD_NONE;
}

/* The ground nets of an IC that have a capacitor from one of its supply nets. */
typedef struct {
    uint32_t nets[SUPPLY_GROUNDS];
    uint64_t domains[SUPPLY_GROUNDS]; /* One bit for each domain of the ground pins on the net. */
    size_t count;
    bool more;
} SupplyGrounds;

/* The domain in the name of a supply or ground pin: "A" for "AVDD", "VDDA", "AGND" and
 * "VSSA", and none for "VDD" and "GND". The result is one bit. */
static uint64_t pin_domain(const CpRcCircuit *c, uint32_t pad)
{
    static const uint32_t bits = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_GROUND;
    char name[CP_NAME_CAP];
    char domain = cp_rc_pin_channel(c, pad, bits);
    cp_rc_pad_function(c, pad, name);
    if (cp_rc_name_has(name, " AVDD* AVCC* AVSS* AGND* ")) {
        domain = 'A';
    } else if (cp_rc_name_has(name, " DVDD* DVCC* DVSS* DGND* ")) {
        domain = 'D';
    } else if (cp_rc_name_has(name, " PVDD* PVCC* PVIN* PVSS* PGND* ")) {
        domain = 'P';
    }
    return domain == '\0' ? 1U : UINT64_C(1) << (((unsigned)(unsigned char)domain % 63U) + 1U);
}

/* True if the current of a supply can go back through this pin. An input at ground says
 * nothing about it. */
static bool returns_current(const CpRcCircuit *c, uint32_t pad)
{
    char type[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->pin_type, type);
    return (bool)(cp_rc_net_class(c, cp_rc_pad_of(c, pad)->net) == CP_RC_NET_GROUND
                  && ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GROUND) != 0U || cp_rc_name_starts(type, "POWER_IN")));
}

/* Collect the grounds that the IC and a capacitor of the supply net have in common. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static SupplyGrounds supply_grounds(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    SupplyGrounds found = {{CP_BOARD_NONE}, {0U}, 0U, false};
    uint32_t without = CP_BOARD_NONE; /* The last ground net without a capacitor. */
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t ground = cp_rc_pad_of(c, pad)->net;
        size_t at = 0U;
        if (ground == without || !returns_current(c, pad)) {
            continue;
        }
        while (at < found.count && found.nets[at] != ground) {
            at++;
        }
        if (at == found.count && !has_capacitor(c, net, ground)) {
            without = ground;
            continue;
        }
        if (at == (size_t)SUPPLY_GROUNDS) {
            found.more = true;
            break;
        }
        found.nets[at] = ground;
        found.domains[at] |= pin_domain(c, pad);
        found.count += at == found.count ? 1U : 0U;
    }
    return found;
}

/* The ground net of the capacitor for this supply pin, or CP_BOARD_NONE. If the supply has
 * capacitors to several grounds of the IC, the names of the pins must show which one. */
static uint32_t pin_ground(const CpRcCircuit *c, const SupplyGrounds *grounds, uint32_t pin)
{
    uint32_t found = CP_BOARD_NONE;
    size_t count = 0U;
    if (grounds->count == 1U && !grounds->more) {
        return grounds->nets[0];
    }
    const uint64_t domain = pin_domain(c, pin);
    for (size_t i = 0U; i < grounds->count; ++i) {
        if ((grounds->domains[i] & domain) != 0U) {
            found = grounds->nets[i];
            count++;
        }
    }
    return count == 1U && !grounds->more ? found : CP_BOARD_NONE;
}

/* Record the capacitor between the supply pin and this ground net. number is that of the pin. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void prove_capacitor(CpRcCircuit *c, uint32_t pin, uint32_t ground, uint32_t number)
{
    const CpRcPlace place = {cp_rc_pad_of(c, pin)->net, ground, pin};
    CpRcItem serves = cp_rc_item_pad(pin);
    uint32_t cap = cp_rc_select_capacitor(c, CP_OBL_DECOUPLING_PIN_DISTANCE, serves, &place);
    if (cap == CP_BOARD_NONE) {
        return;
    }
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PAD + number, cp_rc_item_pad(cp_rc_part_pad_on(c, cap, place.net)));
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_SERVED + number, serves);
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_GROUND_PAD + number, cp_rc_item_pad(cp_rc_part_pad_on(c, cap, ground)));
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PLANE + number, cp_rc_item_net(ground));
}

/* Propose the obligations of the capacitor for the supply pin with this number. */
static void propose_decoupling(CpRcCircuit *c, uint32_t number)
{
    const uint32_t supply = (uint32_t)CP_RC_SLOT_PAD + number;
    const uint32_t end = (uint32_t)CP_RC_SLOT_GROUND_PAD + number;
    const uint32_t plane = (uint32_t)CP_RC_SLOT_PLANE + number;
    const CpRcItem first = cp_rc_proven_object(c, supply);
    if (first.index == CP_BOARD_NONE) {
        return;
    }
    cp_rc_match_fact(c, "$1 serves $2 and connects to $3.", cp_rc_item_part(cp_rc_pad_of(c, first.index)->footprint),
                     cp_rc_proven_object(c, (uint32_t)CP_RC_SLOT_SERVED + number), cp_rc_proven_object(c, plane));
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, supply);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SERVES, (uint32_t)CP_RC_SLOT_SERVED + number);
    cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, plane);
    cp_rc_draft_propose(c, CP_OBL_DECOUPLING_PIN_DISTANCE, "The capacitor is close to the supply pin.");
    cp_rc_draft_propose(c, CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                        "The loop through the capacitor has a low inductance.");
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, end);
    cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, plane);
    cp_rc_draft_propose(c, CP_OBL_DECOUPLING_OWN_GROUND_VIA,
                        "The ground pad of the capacitor has its own via close to it.");
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, supply);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, end);
    cp_rc_draft_propose(c, CP_OBL_DECOUPLING_THIN_CONNECTION,
                        "No thin trace is between a pad of the capacitor and its via.");
}

/* Say why nothing shows the capacitor for a supply. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void supply_missing(CpRcCircuit *c, uint32_t net, size_t grounds)
{
    CpRcItem item = cp_rc_item_net(net);
    if (cp_rc_net_capacitors(c, net) == 0U) {
        cp_rc_match_lacks(c, CP_RC_PROOF_ENDS | CP_RC_PROOF_RETURN, "No capacitor connects $1 to ground.", item);
    } else if (grounds == 0U) {
        cp_rc_match_lacks(c, CP_RC_PROOF_RETURN, "No capacitor of $1 has its ground at a ground pin of the IC.", item);
    } else {
        cp_rc_match_lacks(c, CP_RC_PROOF_RETURN, "The capacitors of $1 go to several grounds of the IC, and the pin names do not show which one is correct.",
                          item);
    }
}

static void check_supply(CpRcCircuit *c, uint32_t part, uint32_t first)
{
    uint32_t net = cp_rc_pad_of(c, first)->net;
    if (!cp_rc_match_begin(c, CP_RECOG_DECOUPLING, part, net)) {
        return;
    }
    cp_rc_match_fact(c, "$1 takes power from $2.", cp_rc_item_pad(first), cp_rc_item_net(net),
                     cp_rc_item_none());
    const uint32_t pads = cp_rc_part_of(c, part)->pad_count;
    const SupplyGrounds grounds = supply_grounds(c, part, net);
    bool known = true;
    uint32_t pin = first;
    for (uint32_t i = 0U; i < pads && pin != CP_BOARD_NONE && known; ++i) {
        known = (bool)(pin_ground(c, &grounds, pin) != CP_BOARD_NONE);
        pin = grounds.count == 1U ? CP_BOARD_NONE : next_supply_pin(c, part, net, pin + 1U);
    }
    if (!known) {
        supply_missing(c, net, grounds.count);
    }
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, supply_pin(c, first));
    cp_rc_match_prove(c, CP_RC_PROOF_ENDS, (bool)(cp_rc_net_capacitors(c, net) > 0U));
    cp_rc_match_prove(c, CP_RC_PROOF_RETURN, known);
    /* Without a set, the pins behind the last fact change nothing. */
    const uint32_t shown = c->set == NULL && pads > (uint32_t)CP_RECOG_FACTS ? (uint32_t)CP_RECOG_FACTS + 1U : pads;
    uint32_t served = 0U;
    pin = known ? first : CP_BOARD_NONE;
    for (uint32_t i = 0U; i < shown && pin != CP_BOARD_NONE && !c->failed; ++i) {
        prove_capacitor(c, pin, pin_ground(c, &grounds, pin), i);
        served++;
        pin = next_supply_pin(c, part, net, pin + 1U);
    }
    if (!cp_rc_match_certain(c, CP_RC_LIST_DECOUPLING)) {
        return;
    }
    for (uint32_t i = 0U; i < served && !c->failed; ++i) {
        propose_decoupling(c, i);
    }
}

/* Look at each supply net of the IC one time: at its first supply pin. */
static void find_supplies(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t pin = next_supply_pin(c, part, CP_BOARD_NONE, fp->first_pad);
    for (uint32_t i = 0U; i < fp->pad_count && pin != CP_BOARD_NONE; ++i) {
        uint32_t net = cp_rc_pad_of(c, pin)->net;
        if (next_supply_pin(c, part, net, fp->first_pad) == pin) {
            check_supply(c, part, pin);
        }
        pin = next_supply_pin(c, part, CP_BOARD_NONE, pin + 1U);
    }
}

void cp_rc_find_decoupling(CpRcCircuit *c)
{
    for (uint32_t n = 0U; n < c->board->counts.footprints && !c->failed; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        /* The supply pin of a protection part is only a clamp. */
        if (cp_rc_class_of(c, part) == CP_RC_PART_IC && !cp_rc_protection_name(c, part)) {
            find_supplies(c, part);
        }
    }
}
