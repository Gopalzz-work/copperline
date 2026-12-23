#include "recognise_circuit.h"
#include "recognise_name.h"
#include "text.h"

/* Converters, gate drivers, sense resistors, thermal pads and decoupling. */

enum {
    SWITCH_PARTS = 8,
    MIN_PADS_BESIDE = 2,
    AREA_FACTOR = 4,
    TAB_FACTOR = 2,
    MAX_PADS_SORT = 4096,
    GATES_COMPARED = 16 /* On one gate net, for a pair of switches. */
};

/* 1 ohm */
#define SENSE_MAX_MICRO UINT64_C(1000000)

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
    uint32_t output; /* A pin of an IC that switches if a diode is there. */
    uint32_t other;  /* A pin of an IC with a name that no rule knows. */
    uint32_t parts[SWITCH_PARTS]; /* Transistors and diodes. */
    size_t part_count;
    size_t transistors;
    size_t diodes;
    bool to_ground;  /* A transistor or diode goes to ground. */
    bool low_side;   /* A transistor goes to ground. */
    uint32_t rail;   /* The other net that a transistor or diode goes to. */
    uint32_t hot;    /* The supply side of the loop with the switched current. */
    uint32_t shunt;  /* A sense resistor between a transistor and ground. */
    uint32_t foot;   /* The net between them. */
    uint32_t top;    /* A sense resistor between a transistor and the supply. */
    uint32_t head;   /* The net between them. */
    bool open;       /* A transistor goes to a net that no rule knows. */
    bool unclear;    /* A step-up or a step-down converter: the names do not say. */
    char channel;    /* The channel of the switch pin, or 0. */
} SwitchNode;

static const SwitchNode empty_node = {
    .inductor = CP_BOARD_NONE, .sw = CP_BOARD_NONE, .out = CP_BOARD_NONE, .far = CP_BOARD_NONE,
    .series = CP_BOARD_NONE, .chip = CP_BOARD_NONE, .pin = CP_BOARD_NONE, .loose = CP_BOARD_NONE,
    .output = CP_BOARD_NONE, .other = CP_BOARD_NONE, .rail = CP_BOARD_NONE, .hot = CP_BOARD_NONE,
    .shunt = CP_BOARD_NONE, .foot = CP_BOARD_NONE, .top = CP_BOARD_NONE, .head = CP_BOARD_NONE
};

/* The transistor of a converter, in an IC or not: a source, drain, emitter or collector. */
static const uint32_t weak_switch = (uint32_t)CP_RC_PIN_SOURCE | (uint32_t)CP_RC_PIN_DRAIN
    | (uint32_t)CP_RC_PIN_SWITCH_WEAK;

/* The value of a resistor is above zero and at most 1 ohm. */
static bool is_low_value(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    uint64_t micro = 0U;
    return (bool)(cp_rc_part_value(c, part, value) && cp_rc_value_ohms(value, &micro)
                  && micro > 0U && micro <= SENSE_MAX_MICRO);
}

/* Find a sense resistor from the net to ground. */
static uint32_t ground_shunt(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR && is_low_value(c, part)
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
            && cp_rc_net_capacitors(c, other) > 0U && is_low_value(c, part)) {
            *supply = other;
            return part;
        }
    }
    return CP_BOARD_NONE;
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
    if (cp_rc_net_capacitors(c, net) > 0U) {
        node->rail = net;
        return false;
    }
    uint32_t top = supply_shunt(c, net, &supply);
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
    node->open = (bool)(node->open
                        || (!foot && (cp_rc_pad_bits(c, pad) & weak_switch) != 0U));
    return foot;
}

/* The digits in the name of a pin, as bits. */
static uint32_t pin_digits(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    uint32_t digits = 0U;
    cp_rc_pad_function(c, pad, name);
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (name[i] >= '0' && name[i] <= '9') {
            digits |= UINT32_C(1) << (uint32_t)(name[i] - '0');
        }
    }
    return digits;
}

static bool is_gate(const CpRcCircuit *c, uint32_t pad)
{
    return (bool)((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GATE) != 0U);
}

/* The digits of the pins on the net without the gate pins, if the part has two transistors. The pins
 * of one transistor have the same digit: S1, G1 and D1. Return 0 for a part
 * with one gate pin or without digits. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t channel_digits(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t digits = 0U;
    uint32_t gate = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, 0U);
    if (gate == CP_BOARD_NONE
        || cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, gate + 1U) == CP_BOARD_NONE) {
        return 0U;
    }
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        if (cp_rc_pad_of(c, fp->first_pad + i)->net == net && !is_gate(c, fp->first_pad + i)) {
            digits |= pin_digits(c, fp->first_pad + i);
        }
    }
    return digits;
}

static void add_switch_part(const CpRcCircuit *c, SwitchNode *node, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (size_t i = 0U; i < node->part_count; ++i) {
        if (node->parts[i] == part) {
            return;
        }
    }
    if (node->part_count >= (size_t)SWITCH_PARTS) {
        return;
    }
    /* In the order of the references, not in the order of the file. */
    size_t at = node->part_count;
    while (at > 0U && cp_rc_part_before(c, part, node->parts[at - 1U])) {
        node->parts[at] = node->parts[at - 1U];
        at--;
    }
    node->parts[at] = part;
    node->part_count++;
    if (cp_rc_class_of(c, part) == CP_RC_PART_DIODE) {
        node->diodes++;
    } else {
        node->transistors++;
    }
    uint32_t channel = channel_digits(c, part, node->sw);
    bool ground = false;
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t pad = fp->first_pad + i;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        uint32_t digits = pin_digits(c, pad);
        bool other = (bool)(channel != 0U && digits != 0U && (channel & digits) == 0U);
        if (net != node->sw && !is_gate(c, pad) && !other && cp_rc_net_real(c, net)) {
            ground = (bool)(add_far_net(c, node, pad) || ground);
        }
    }
    node->to_ground = (bool)(node->to_ground || ground);
    node->low_side = (bool)(node->low_side
                            || (ground && cp_rc_class_of(c, part) == CP_RC_PART_TRANSISTOR));
}

static void add_chip_pin(const CpRcCircuit *c, SwitchNode *node, uint32_t pad)
{
    bool named = (bool)((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_SWITCH) != 0U);
    if (named && node->pin == CP_BOARD_NONE) {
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

/* Many step-down converters have the name "OUT" for the switch pin. A diode to
 * ground shows that it switches. In a step-up converter, the diode goes from the
 * transistor to another supply than the inductor. */
static bool diode_switches(const CpRcCircuit *c, const SwitchNode *node)
{
    bool up = (bool)((cp_rc_pad_bits(c, node->output) & weak_switch) != 0U
                     && node->rail != CP_BOARD_NONE && node->rail != node->out);
    return (bool)(node->diodes > 0U && node->transistors == 0U && (node->to_ground || up));
}

/* Look at all pads of the switch net. Return false if the net cannot be a
 * switch node: ground, a net with a capacitor to ground, or a connector. */
static bool look_at_node(const CpRcCircuit *c, SwitchNode *node)
{
    uint32_t pads = cp_rc_net_pads(c, node->sw);
    if (cp_rc_net_class(c, node->sw) == CP_RC_NET_GROUND
        || cp_rc_net_capacitors(c, node->sw) > 0U) {
        return false;
    }
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, node->sw, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        CpRcPartClass type = cp_rc_class_of(c, part);
        if (type == CP_RC_PART_CONNECTOR) {
            return false;
        }
        if (type == CP_RC_PART_TRANSISTOR || type == CP_RC_PART_DIODE) {
            add_switch_part(c, node, part);
        } else if (type == CP_RC_PART_IC) {
            add_chip_pin(c, node, pad);
        }
    }
    if (node->pin == CP_BOARD_NONE && node->output != CP_BOARD_NONE && diode_switches(c, node)) {
        node->pin = node->output;
        node->chip = cp_rc_pad_of(c, node->pin)->footprint;
        node->channel = cp_rc_pin_channel(c, node->pin, (uint32_t)CP_RC_PIN_POWER_OUT);
    }
    return true;
}

/* True if the other end of the inductor is also a switch pin of the IC. */
static bool second_node(const CpRcCircuit *c, const SwitchNode *node)
{
    uint32_t far = node->chip == CP_BOARD_NONE ? CP_BOARD_NONE
        : cp_rc_part_pad_on(c, node->chip, node->out);
    return (bool)(far != CP_BOARD_NONE
                  && (cp_rc_pad_bits(c, far) & (uint32_t)CP_RC_PIN_SWITCH) != 0U);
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

/* Return 2 for a converter, 1 for a possible one and 0 for another circuit. */
static unsigned judge_node(const CpRcCircuit *c, const SwitchNode *node)
{
    bool output = output_side(c, node->out);
    bool both = (bool)(!output && second_node(c, node));
    if (node->pin != CP_BOARD_NONE && (output || both)) {
        return 2U;
    }
    bool rails = (bool)(node->to_ground && node->rail != CP_BOARD_NONE);
    if (output && node->transistors > 0U && (rails || node->diodes > 0U)) {
        return 2U;
    }
    if (output && node->loose != CP_BOARD_NONE && node->diodes > 0U) {
        return 2U;
    }
    bool unknown = (bool)(node->other != CP_BOARD_NONE && node->diodes > 0U && node->to_ground);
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
        cp_rc_match_fact(c, "$1 switches $2.", cp_rc_item_part(node->parts[i]), sw,
                         cp_rc_item_none());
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

static uint32_t pad_or_none(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    return part == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_part_pad_on(c, part, net);
}

/* The first part of the converter with a pad on the net, or on ground if the
 * net is CP_BOARD_NONE. */
static uint32_t element_pad(const CpRcCircuit *c, const SwitchNode *node, uint32_t net)
{
    static const uint32_t power = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_SUPPLY
        | (uint32_t)CP_RC_PIN_POWER_OUT | (uint32_t)CP_RC_PIN_DRAIN
        | (uint32_t)CP_RC_PIN_SWITCH_WEAK;
    for (size_t i = 0U; i < node->part_count; ++i) {
        uint32_t pad = net == CP_BOARD_NONE ? cp_rc_ground_pad(c, node->parts[i])
            : cp_rc_part_pad_on(c, node->parts[i], net);
        if (pad != CP_BOARD_NONE) {
            return pad;
        }
    }
    if (node->chip == CP_BOARD_NONE) {
        return CP_BOARD_NONE;
    }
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

/* The loop is: capacitor, high element, switch node, low element, capacitor. */
static void propose_loop(CpRcCircuit *c, const SwitchNode *node)
{
    static const char length_text[] = "The loop with the switched current is short.";
    static const char layer_text[] = "The loop with the switched current uses few layers.";
    CpRcItem sw = cp_rc_item_net(node->sw);
    if (cp_rc_net_class(c, node->out) == CP_RC_NET_GROUND) {
        cp_rc_match_missing(c, "$1 is in an inverting converter. Its loop has two capacitors, so it has no obligation for this loop.",
                            sw);
        return;
    }
    if (node->unclear) {
        cp_rc_match_missing(c, "The names do not show if the converter at $1 steps up or down, so it has no obligation for this loop.",
                            sw);
        return;
    }
    uint32_t high = node->hot == CP_BOARD_NONE ? CP_BOARD_NONE
        : element_pad(c, node, node->top == CP_BOARD_NONE ? node->hot : node->head);
    uint32_t low = element_pad(c, node, CP_BOARD_NONE);
    bool shunt = (bool)(low == CP_BOARD_NONE && node->shunt != CP_BOARD_NONE);
    low = shunt ? element_pad(c, node, node->foot) : low;
    uint32_t cap = high == CP_BOARD_NONE ? CP_BOARD_NONE
        : cp_rc_select_capacitor(c, CP_OBL_SWITCHING_LOOP_LENGTH, sw, node->hot, high);
    if (cap == CP_BOARD_NONE || low == CP_BOARD_NONE) {
        cp_rc_match_missing(c, "The capacitor of the switched loop was not found, so $1 has no obligation for this loop.",
                            sw);
        return;
    }
    uint32_t high_part = cp_rc_pad_of(c, high)->footprint;
    uint32_t low_part = cp_rc_pad_of(c, low)->footprint;
    cp_rc_match_fact(c, "$1 connects $2 to ground beside the switch.", cp_rc_item_part(cap),
                     cp_rc_item_net(node->hot), cp_rc_item_none());
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(cp_rc_part_pad_on(c, cap, node->hot)));
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(pad_or_none(c, node->top, node->hot)));
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(pad_or_none(c, node->top, node->head)));
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(high));
    if (high_part != low_part) {
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(pad_or_none(c, high_part, node->sw)));
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(pad_or_none(c, low_part, node->sw)));
    }
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(low));
    if (shunt) {
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT,
                        cp_rc_item_pad(cp_rc_part_pad_on(c, node->shunt, node->foot)));
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(cp_rc_ground_pad(c, node->shunt)));
    }
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(cp_rc_ground_pad(c, cap)));
    cp_rc_draft_add(c, CP_OBL_ROLE_SERVES, sw);
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_LOOP_LENGTH, length_text);
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_LOOP_LAYERS, layer_text);
}

static void propose_current(CpRcCircuit *c, const uint32_t *nets, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (nets[i] == CP_BOARD_NONE || cp_rc_net_class(c, nets[i]) == CP_RC_NET_GROUND) {
            continue;
        }
        cp_rc_draft_begin(c);
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(nets[i]));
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

/* The feedback pin, or CP_BOARD_NONE. The pin of another channel is not
 * correct, unless one inductor has two switch nodes. A pin that senses directly
 * at the output, such as "VOS" or "FB" for a fixed output, counts only with
 * at_output: its net is a pad of the inductor and cannot stay away from it. */
static uint32_t feedback_pin(const CpRcCircuit *c, const SwitchNode *nodes, size_t count,
                             bool at_output)
{
    if (nodes[0].chip == CP_BOARD_NONE) {
        return CP_BOARD_NONE;
    }
    const CpBoardFootprint *fp = cp_rc_part_of(c, nodes[0].chip);
    CpRcPinQuery query = {nodes[0].chip, CP_BOARD_NONE, false, (uint32_t)CP_RC_PIN_FEEDBACK,
                          nodes[0].channel, CP_BOARD_NONE};
    uint32_t best = CP_BOARD_NONE;
    unsigned best_score = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        unsigned score = cp_rc_pin_score(c, pad, &query);
        bool other = (bool)(score > best_score && count == 1U
                            && cp_rc_pin_other_channel(c, pad, &query));
        bool fits = at_output ? (bool)(net == nodes[0].out || net == nodes[0].far)
            : (bool)(!is_power_net(nodes, count, net) && cp_rc_net_class(c, net) != CP_RC_NET_GROUND);
        if (score > best_score && !other && fits && cp_rc_net_real(c, net)) {
            best = pad;
            best_score = score;
        }
    }
    return best;
}

/* The net of the feedback pin, or CP_BOARD_NONE. It is not the output net. */
static uint32_t feedback_net(const CpRcCircuit *c, const SwitchNode *nodes, size_t count)
{
    uint32_t pin = feedback_pin(c, nodes, count, false);
    return pin == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, pin)->net;
}

/* True if the IC gives this supply itself: "VCC" can be an output for the logic. */
static bool gives_supply(const CpRcCircuit *c, uint32_t pad)
{
    char type[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->pin_type, type);
    return (bool)(cp_text_is(type, "POWER_OUT") || cp_text_is(type, "OUTPUT"));
}

/* The only supply net of the IC, for an IC without an input with a known name.
 * If there are several, no name says which one the switches use. */
static uint32_t only_supply(const CpRcCircuit *c, const SwitchNode *node, bool *several)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, node->chip);
    uint32_t found = CP_BOARD_NONE;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (net == found || net == node->out || cp_rc_net_capacitors(c, net) == 0U
            || (cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_SUPPLY) == 0U || gives_supply(c, pad)) {
            continue;
        }
        *several = (bool)(*several || found != CP_BOARD_NONE);
        found = net;
    }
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
    uint32_t feedback = feedback_net(c, node, 1U);
    if (linked(c, feedback, output, true) || linked(c, in, node->out, false)) {
        return output;
    }
    uint32_t own = rail_of(c, node, (uint32_t)CP_RC_PIN_POWER_OUT, CP_BOARD_NONE);
    if (in != CP_BOARD_NONE
        && (own == node->out || linked(c, feedback, node->out, true) || feedback == CP_BOARD_NONE)) {
        node->unclear = (bool)(own != node->out && feedback == CP_BOARD_NONE);
        return node->unclear ? CP_BOARD_NONE : in;
    }
    return in;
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
        && !linked(c, feedback_net(c, node, 1U), output, true)) {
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

static void propose_feedback(CpRcCircuit *c, const SwitchNode *nodes, size_t count)
{
    uint32_t net = feedback_net(c, nodes, count);
    uint32_t chip = nodes[0].chip;
    uint32_t sense = net == CP_BOARD_NONE ? feedback_pin(c, nodes, count, true) : CP_BOARD_NONE;
    if (net == CP_BOARD_NONE && sense == CP_BOARD_NONE) {
        if (chip != CP_BOARD_NONE && c->match->missing[0] == '\0'
            && cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_FEEDBACK, 0U) == CP_BOARD_NONE) {
            cp_rc_match_missing(c, "No pin of $1 has the name of a feedback pin.",
                                cp_rc_item_part(chip));
        }
        return;
    }
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT,
                    sense == CP_BOARD_NONE ? cp_rc_item_net(net) : cp_rc_item_pad(sense));
    for (size_t i = 0U; i < count; ++i) {
        cp_rc_draft_add(c, CP_OBL_ROLE_AWAY_FROM, cp_rc_item_net(nodes[i].sw));
    }
    cp_rc_draft_add(c, CP_OBL_ROLE_AWAY_FROM, cp_rc_item_part(nodes[0].inductor));
    if (sense != CP_BOARD_NONE) {
        cp_rc_draft_propose(c, CP_OBL_GENERAL_PERSON_CHECK,
                            "The sense trace starts at the output capacitor and stays away from the switch node.");
        return;
    }
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
                        "The feedback net stays away from the switch node and the inductor.");
}

/* A converter has one switch node, or two at the ends of one inductor. */
static void propose_converter(CpRcCircuit *c, const SwitchNode *nodes, size_t count)
{
    const uint32_t power[6] = {nodes[0].hot, nodes[0].head, nodes[0].sw, nodes[0].out,
                               nodes[0].far, count > 1U ? nodes[1].hot : CP_BOARD_NONE};
    for (size_t i = 0U; i < count; ++i) {
        propose_loop(c, &nodes[i]);
        cp_rc_draft_begin(c);
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(nodes[i].sw));
        cp_rc_draft_propose(c, CP_OBL_SWITCHING_NODE_AREA,
                            "The switch node has a small copper area.");
    }
    propose_feedback(c, nodes, count);
    propose_current(c, power, 6U);
}

/* Look at the inductor from its two ends. nodes[0] receives the switch node. If
 * the two ends are switch nodes of one IC, nodes[1] receives the second one:
 * the node of the output, which has the higher number. Return the count. */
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

static size_t read_nodes(const CpRcCircuit *c, uint32_t part, SwitchNode nodes[2], unsigned *judged)
{
    const uint32_t *ends = c->r->parts[part].ends;
    unsigned scores[2] = {0U, 0U};
    for (size_t side = 0U; side < 2U; ++side) {
        nodes[side] = empty_node;
        nodes[side].inductor = part;
        nodes[side].sw = ends[side];
        nodes[side].out = ends[1U - side];
        nodes[side].far = ends[1U - side];
        find_output_shunt(c, &nodes[side]);
        scores[side] = look_at_node(c, &nodes[side]) ? judge_node(c, &nodes[side]) : 0U;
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
    return both ? 2U : 1U;
}

static void check_inductor(CpRcCircuit *c, uint32_t part)
{
    SwitchNode nodes[2] = {empty_node, empty_node};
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
    uint32_t owner = best->chip != CP_BOARD_NONE ? best->chip : best->inductor;
    if (!cp_rc_match_begin(c, CP_RECOG_CONVERTER, owner, best->sw)) {
        return;
    }
    converter_facts(c, best);
    if (score == 1U) {
        cp_rc_match_possible(c);
        if (best->pin != CP_BOARD_NONE) {
            cp_rc_match_missing(c, "$1 has no capacitor to ground.", cp_rc_item_net(best->out));
        } else if (best->loose != CP_BOARD_NONE) {
            cp_rc_match_missing(c, "$1 has no pin name, and no diode or transistor is on the net.",
                                cp_rc_item_pad(best->loose));
        } else {
            cp_rc_match_missing(c, "The name of $1 does not say that it is a switch pin.",
                                cp_rc_item_pad(best->other));
        }
        return;
    }
    propose_converter(c, nodes, count);
}

/* True if a match has this net as its main net. */
static bool has_match(const CpRcCircuit *c, uint32_t net)
{
    for (size_t i = 0U; i < c->r->match_count && net != CP_BOARD_NONE; ++i) {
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

/* A half bridge without an inductor drives a motor or another load through a
 * connector. Its supply has the same loop with the switched current. */
static void check_bridge(CpRcCircuit *c, uint32_t net)
{
    SwitchNode node = empty_node;
    uint32_t pads = cp_rc_net_pads(c, net);
    node.sw = net;
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (cp_rc_class_of(c, part) == CP_RC_PART_TRANSISTOR && !is_gate(c, cp_rc_net_pad(c, net, i))
            && cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, 0U) != CP_BOARD_NONE) {
            add_switch_part(c, &node, part);
        }
    }
    if (!node.low_side || cp_rc_net_class(c, node.rail) != CP_RC_NET_SUPPLY || has_converter(c, net)
        || !cp_rc_match_begin(c, CP_RECOG_CONVERTER, CP_BOARD_NONE, net)) {
        return;
    }
    node.hot = node.rail;
    for (size_t i = 0U; i < node.part_count && i < 2U; ++i) {
        cp_rc_match_fact(c, "$1 switches $2.", cp_rc_item_part(node.parts[i]), cp_rc_item_net(net),
                         cp_rc_item_none());
    }
    cp_rc_match_fact(c, "They are a half bridge from $1 to ground.", cp_rc_item_net(node.rail),
                     cp_rc_item_none(), cp_rc_item_none());
    propose_converter(c, &node, 1U);
}

void cp_rc_find_converters(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
        if (cp_rc_class_of(c, part) == CP_RC_PART_INDUCTOR
            && c->r->parts[part].ends[0] != CP_BOARD_NONE) {
            check_inductor(c, part);
        }
    }
    for (uint32_t net = 0U; net < c->board->net_count && !c->failed; ++net) {
        if (cp_rc_net_real(c, net) && cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL
            && cp_rc_net_capacitors(c, net) == 0U) {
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

/* An IC with an output name such as "OUT" is a gate driver only if it has a
 * logic input and no amplifier input. */
static bool is_driver(const CpRcCircuit *c, uint32_t pin)
{
    uint32_t chip = cp_rc_pad_of(c, pin)->footprint;
    if ((cp_rc_pad_bits(c, pin) & (uint32_t)CP_RC_PIN_DRIVE) != 0U) {
        return true;
    }
    return (bool)(cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_DRIVE_IN, 0U) != CP_BOARD_NONE
                  && cp_rc_part_pin(c, chip, (uint32_t)CP_RC_PIN_SENSE_WEAK
                                    | (uint32_t)CP_RC_PIN_FEEDBACK, 0U) == CP_BOARD_NONE);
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

/* A pin of the transistor with this gate. A dual transistor has two sources.
 * Return CP_BOARD_NONE if the names do not say which pin is correct. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t gate_partner(const CpRcCircuit *c, uint32_t gate, uint32_t bits)
{
    CpRcPinQuery query = {cp_rc_pad_of(c, gate)->footprint, CP_BOARD_NONE, false, bits,
                          cp_rc_pin_channel(c, gate, (uint32_t)CP_RC_PIN_GATE), gate};
    uint32_t pin = cp_rc_best_pin(c, &query);
    if (pin == CP_BOARD_NONE || cp_rc_pin_other_channel(c, pin, &query)) {
        return CP_BOARD_NONE;
    }
    /* Two transistors with the names "G", "S" and "D" have no channel. */
    bool two = (bool)(several_nets(c, query.part, (uint32_t)CP_RC_PIN_GATE)
                      && several_nets(c, query.part, bits));
    return query.channel == '\0' && two ? CP_BOARD_NONE : pin;
}

/* True if a resistor of at most 1 ohm connects the net to a supply. */
static bool shunt_to_supply(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR && is_low_value(c, part)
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
    uint32_t count = cp_rc_net_pads(c, gates);
    if (pads[0] == CP_BOARD_NONE || pads[1] == CP_BOARD_NONE) {
        return false;
    }
    const uint32_t own[2] = {cp_rc_pad_of(c, pads[0])->net, cp_rc_pad_of(c, pads[1])->net};
    for (uint32_t i = 0U; i < count && i < (uint32_t)GATES_COMPARED; ++i) {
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

/* A transistor between two supplies is a load switch. Its gate is slow. One end
 * can have a shunt. The output of a hot-swap controller with a "GATE" pin has a
 * capacitor, and its net can have any name. */
static bool is_load_switch(const CpRcCircuit *c, const GateDrive *drive)
{
    char name[CP_NAME_CAP];
    const uint32_t pads[2] = {gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_SOURCE),
                              gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_DRAIN)};
    size_t supplies = 0U;
    size_t loads = 0U;
    if (back_to_back(c, drive, pads)) {
        return true;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        uint32_t net = pads[i] == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, pads[i])->net;
        CpRcNetClass type = cp_rc_net_class(c, net);
        if (type == CP_RC_NET_SUPPLY || (type == CP_RC_NET_SIGNAL && shunt_to_supply(c, net))) {
            supplies++;
        } else if (type == CP_RC_NET_SIGNAL && cp_rc_net_capacitors(c, net) > 0U) {
            loads++;
        }
    }
    cp_rc_pad_function(c, drive->output, name);
    return (bool)(supplies == 2U || (supplies == 1U && loads == 1U && cp_rc_name_starts(name, "GATE")));
}

static void propose_gate(CpRcCircuit *c, const GateDrive *drive)
{
    uint32_t source = gate_partner(c, drive->gate, (uint32_t)CP_RC_PIN_SOURCE);
    if (source == CP_BOARD_NONE) {
        cp_rc_match_possible(c);
        cp_rc_match_missing(c, "The pin names do not show the source for $1.", cp_rc_item_pad(drive->gate));
        return;
    }
    uint32_t net = cp_rc_pad_of(c, source)->net;
    CpRcPinQuery query = {cp_rc_pad_of(c, drive->output)->footprint, net, false,
                          (uint32_t)CP_RC_PIN_GROUND | (uint32_t)CP_RC_PIN_SWITCH, '\0',
                          drive->output};
    uint32_t back = net == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_best_pin(c, &query);
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(drive->output));
    if (drive->series != CP_BOARD_NONE) {
        uint32_t near = cp_rc_part_pad_on(c, drive->series, cp_rc_pad_of(c, drive->output)->net);
        uint32_t far = cp_rc_part_pad_on(c, drive->series, cp_rc_pad_of(c, drive->gate)->net);
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(near));
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(far));
    }
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(drive->gate));
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(source));
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(back));
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_LOOP_LENGTH,
                        "The loop of the gate current is short.");
    cp_rc_draft_propose(c, CP_OBL_SWITCHING_LOOP_LAYERS,
                        "The loop of the gate current uses few layers.");
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(cp_rc_pad_of(c, drive->gate)->net));
    cp_rc_draft_propose(c, CP_OBL_CURRENT_COPPER_WIDTH,
                        "The gate trace is wide enough for the gate current.");
    cp_rc_draft_propose(c, CP_OBL_CURRENT_DENSITY,
                        "No branch of the gate trace has too much current for its copper.");
}

static void check_gate(CpRcCircuit *c, uint32_t gate)
{
    static const uint32_t outputs = (uint32_t)CP_RC_PIN_DRIVE | (uint32_t)CP_RC_PIN_DRIVE_WEAK;
    GateDrive drive = {gate, CP_BOARD_NONE, CP_BOARD_NONE};
    uint32_t net = cp_rc_pad_of(c, gate)->net;
    if (cp_rc_net_class(c, net) != CP_RC_NET_SIGNAL) {
        return;
    }
    drive.output = cp_rc_chip_pin(c, net, outputs, CP_BOARD_NONE, &drive.series);
    if (drive.output == CP_BOARD_NONE || !is_driver(c, drive.output)
        || is_load_switch(c, &drive)
        || !cp_rc_match_begin(c, CP_RECOG_GATE_DRIVER, cp_rc_pad_of(c, drive.output)->footprint,
                              net)) {
        return;
    }
    cp_rc_match_fact(c, "$1 has the pin name of a gate drive output.",
                     cp_rc_item_pad(drive.output), cp_rc_item_none(), cp_rc_item_none());
    if (drive.series == CP_BOARD_NONE) {
        cp_rc_match_fact(c, "It connects to the gate $1.", cp_rc_item_pad(gate),
                         cp_rc_item_none(), cp_rc_item_none());
    } else {
        cp_rc_match_fact(c, "It connects to the gate $1 through $2.", cp_rc_item_pad(gate),
                         cp_rc_item_part(drive.series), cp_rc_item_none());
    }
    propose_gate(c, &drive);
}

/* Look at each gate of the transistor. A dual transistor has two gates. */
static void find_gates(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t last = CP_BOARD_NONE;
    uint32_t gate = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, 0U);
    for (uint32_t i = 0U; i < fp->pad_count && gate != CP_BOARD_NONE; ++i) {
        uint32_t net = cp_rc_pad_of(c, gate)->net;
        if (net != last) {
            check_gate(c, gate);
        }
        last = net;
        gate = cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, gate + 1U);
    }
}

void cp_rc_find_gate_drivers(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
        if (cp_rc_class_of(c, part) == CP_RC_PART_TRANSISTOR) {
            find_gates(c, part);
        }
    }
}

/* ---- Sense resistors --------------------------------------------------- */

static void propose_sense(CpRcCircuit *c, uint32_t part, const uint32_t pins[2])
{
    const uint32_t *ends = c->r->parts[part].ends;
    cp_rc_draft_begin(c);
    for (size_t i = 0U; i < 2U; ++i) {
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(cp_rc_part_pad_on(c, part, ends[i])));
    }
    cp_rc_draft_add(c, CP_OBL_ROLE_SERVES, cp_rc_item_pad(pins[0]));
    cp_rc_draft_add(c, CP_OBL_ROLE_SERVES, cp_rc_item_pad(pins[1]));
    cp_rc_draft_propose(c, CP_OBL_SENSE_OFF_PAD_STARTS,
                        "Each sense line starts on the pad of the sense resistor.");
    cp_rc_draft_propose(c, CP_OBL_SENSE_UNPAIRED_LENGTH, "The sense lines run side by side.");
    cp_rc_draft_propose(c, CP_OBL_SENSE_PARTS_BETWEEN, "Nothing is between the sense lines.");
    propose_current(c, ends, 2U);
}

/* An amplifier input is weaker evidence than a sense pin. A controller can also
 * measure from its sense pin to its supply pin. */
static CpRcMeasure find_monitor(const CpRcCircuit *c, uint32_t part, uint32_t pins[2])
{
    static const uint32_t strong = (uint32_t)CP_RC_PIN_SENSE;
    static const uint32_t weak = (uint32_t)CP_RC_PIN_SENSE | (uint32_t)CP_RC_PIN_SENSE_WEAK;
    static const uint32_t supply = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    const uint32_t ways[4][2] = {{strong, strong}, {weak, weak}, {strong, supply},
                                 {supply, strong}};
    CpRcMeasure result = CP_RC_MEASURE_NONE;
    for (size_t i = 0U; i < 4U && result == CP_RC_MEASURE_NONE; ++i) {
        result = cp_rc_measured(c, part, ways[i][0], ways[i][1], pins);
    }
    return result;
}

static void check_sense(CpRcCircuit *c, uint32_t part)
{
    uint32_t pins[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    bool shunt = cp_rc_part_has(c, part, " SHUNT* ");
    bool low = is_low_value(c, part);
    CpRcMeasure sensed = low || shunt ? find_monitor(c, part, pins) : CP_RC_MEASURE_NONE;
    if ((!low && !shunt)
        || !cp_rc_match_begin(c, CP_RECOG_SENSE_RESISTOR, part, CP_BOARD_NONE)) {
        return;
    }
    const uint32_t *ends = c->r->parts[part].ends;
    cp_rc_match_fact(c, low ? "$1 has a value of at most 1 ohm." : "$1 has the name of a shunt.",
                     cp_rc_item_part(part), cp_rc_item_none(), cp_rc_item_none());
    cp_rc_match_fact(c, "It connects $1 and $2.", cp_rc_item_net(ends[0]),
                     cp_rc_item_net(ends[1]), cp_rc_item_none());
    if (sensed == CP_RC_MEASURE_NONE || sensed == CP_RC_MEASURE_UNCLEAR) {
        cp_rc_match_possible(c);
        cp_rc_match_missing(c, sensed == CP_RC_MEASURE_UNCLEAR
                                ? "The IC at $1 has two pins with each name, so the sense pins are not known."
                                : "No IC has sense or amplifier inputs at the two ends of $1.",
                            cp_rc_item_part(part));
        return;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        if (pins[i] != CP_BOARD_NONE) {
            cp_rc_match_fact(c, "$1 measures at $2.", cp_rc_item_pad(pins[i]),
                             cp_rc_item_net(ends[i]), cp_rc_item_none());
        }
    }
    if (sensed == CP_RC_MEASURE_ONE_END) {
        cp_rc_match_missing(c, "The IC at $1 has two pins with each name, so the sense pin at ground is not known.",
                            cp_rc_item_part(part));
    }
    propose_sense(c, part, pins);
}

void cp_rc_find_sense(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
        if (cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR
            && c->r->parts[part].ends[0] != CP_BOARD_NONE) {
            check_sense(c, part);
        }
    }
}

/* ---- Thermal pads ------------------------------------------------------ */

static uint64_t pad_area(const CpRcCircuit *c, uint32_t pad)
{
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    if (item->copper_count == 0U) {
        return 0U;
    }
    const CpBoardCopper *copper = &c->board->copper[item->first_copper];
    uint64_t x = copper->size.x > 0 ? (uint64_t)copper->size.x : 0U;
    uint64_t y = copper->size.y > 0 ? (uint64_t)copper->size.y : 0U;
    return x * y;
}

static bool numbered_smd(const CpRcCircuit *c, uint32_t pad)
{
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    return (bool)(item->type == CP_BOARD_PAD_SMD && item->number.len > 0U
                  && pad_area(c, pad) > 0U);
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
            && (best == CP_BOARD_NONE || pad_area(c, pad) > pad_area(c, best))) {
            best = pad;
        }
    }
    for (uint32_t pad = fp->first_pad; pad < end && best != CP_BOARD_NONE; ++pad) {
        if (!numbered_smd(c, pad)
            || cp_board_text_equal(c->board, cp_rc_pad_of(c, pad)->number,
                                   cp_rc_pad_of(c, best)->number)) {
            continue;
        }
        if (pad_area(c, best) / factor < pad_area(c, pad)) {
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
    for (size_t i = 0U; i < c->r->match_count && cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL; ++i) {
        const CpRecogMatch *match = &c->r->matches[i];
        if (match->kind == CP_RECOG_CONVERTER && !match->possible && match->net == net) {
            return true;
        }
    }
    return false;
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
    bool middle = between_pads(c, part, pad);
    if ((!named && !middle) || !cp_rc_match_begin(c, CP_RECOG_THERMAL_PAD, part,
                                                  cp_rc_pad_of(c, pad)->net)) {
        return;
    }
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
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, item);
    if (on_switch_node(c, cp_rc_pad_of(c, pad)->net)) {
        cp_rc_match_missing(c, "$1 is on a switch net, which must be small, so it has no obligation for a plane.",
                            item);
    } else {
        if (middle) {
            cp_rc_draft_propose(c, CP_OBL_HEAT_PAD_VIAS, "The thermal pad has vias to a plane inside it.");
        }
        cp_rc_draft_propose(c, CP_OBL_HEAT_PLANE_CONTACT, "The thermal pad connects to a large plane area.");
    }
    cp_rc_draft_propose(c, CP_OBL_HEAT_COPPER_AREA, "The thermal pad has enough copper on its own layer.");
}

void cp_rc_find_thermal(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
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

static void propose_decoupling(CpRcCircuit *c, uint32_t pin)
{
    uint32_t net = cp_rc_pad_of(c, pin)->net;
    CpRcItem serves = cp_rc_item_pad(pin);
    uint32_t cap = cp_rc_select_capacitor(c, CP_OBL_DECOUPLING_PIN_DISTANCE, serves, net, pin);
    if (cap == CP_BOARD_NONE) {
        return;
    }
    uint32_t supply = cp_rc_part_pad_on(c, cap, net);
    uint32_t ground = cp_rc_ground_pad(c, cap);
    CpRcItem plane = cp_rc_item_net(cp_rc_pad_of(c, ground)->net);
    cp_rc_match_fact(c, "$1 serves $2 and connects to $3.", cp_rc_item_part(cap), serves, plane);
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(supply));
    cp_rc_draft_add(c, CP_OBL_ROLE_SERVES, serves);
    cp_rc_draft_add(c, CP_OBL_ROLE_REFERENCE, plane);
    cp_rc_draft_propose(c, CP_OBL_DECOUPLING_PIN_DISTANCE, "The capacitor is close to the supply pin.");
    cp_rc_draft_propose(c, CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                        "The loop through the capacitor has a low inductance.");
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(ground));
    cp_rc_draft_add(c, CP_OBL_ROLE_REFERENCE, plane);
    cp_rc_draft_propose(c, CP_OBL_DECOUPLING_OWN_GROUND_VIA,
                        "The ground pad of the capacitor has its own via close to it.");
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(supply));
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(ground));
    cp_rc_draft_propose(c, CP_OBL_DECOUPLING_THIN_CONNECTION,
                        "No thin trace is between a pad of the capacitor and its via.");
}

static void check_supply(CpRcCircuit *c, uint32_t part, uint32_t first)
{
    uint32_t net = cp_rc_pad_of(c, first)->net;
    if (!cp_rc_match_begin(c, CP_RECOG_DECOUPLING, part, net)) {
        return;
    }
    cp_rc_match_fact(c, "$1 takes power from $2.", cp_rc_item_pad(first), cp_rc_item_net(net),
                     cp_rc_item_none());
    if (cp_rc_net_capacitors(c, net) == 0U) {
        cp_rc_match_possible(c);
        cp_rc_match_missing(c, "No capacitor connects $1 to ground.", cp_rc_item_net(net));
        return;
    }
    uint32_t pads = cp_rc_part_of(c, part)->pad_count;
    uint32_t pin = first;
    for (uint32_t i = 0U; i < pads && pin != CP_BOARD_NONE && !c->failed; ++i) {
        propose_decoupling(c, pin);
        pin = next_supply_pin(c, part, net, pin + 1U);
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
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
        /* The supply pin of a protection part is only a clamp. */
        if (cp_rc_class_of(c, part) == CP_RC_PART_IC && !cp_rc_protection_name(c, part)) {
            find_supplies(c, part);
        }
    }
}
