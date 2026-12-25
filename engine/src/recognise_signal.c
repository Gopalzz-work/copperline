#include "recognise_circuit.h"
#include "recognise_name.h"
#include "text.h"

/* Crystals, memory lanes, clocks and resets. */

enum {
    LANES = 64, /* Of one IC. A larger number has no match for the rest. */
    LANE_PADS = 9, /* Eight data lines and a strobe. */
    SORT_GAP = 3,
    LANE_BITS = 8,
    LANE_EXTRA = 3, /* Two strobe nets and one mask net. */
    LINE_PARTS = 2,
    LOADS = 4,             /* On one net of a crystal. */
    OTHER_NETS = 8,        /* Of one oscillator. */
    OTHER_CONNECTORS = 32, /* Of the 64 objects of an obligation. */
    SLOT_LINE = 16,        /* The number of the slots of a clock or reset. */
    SLOT_OTHER = 16,       /* The number of the slot of the other nets of an oscillator. */
    MARK_USED = 1,
    MARK_MODULE = 2 /* The output of an oscillator module. */
};

/* The finders mark a net in the work table when it belongs to a match. */
static bool marked(const CpRcCircuit *c, uint32_t net)
{
    return (bool)(c->r->work[net] != 0U);
}

static void mark(CpRcCircuit *c, uint32_t net)
{
    c->r->work[net] = (uint32_t)MARK_USED;
}

static bool is_signal(const CpRcCircuit *c, uint32_t net)
{
    return (bool)(cp_rc_net_real(c, net) && cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL);
}

/* ---- Critical lines ----------------------------------------------------- */

/* Record the net of a line, and the return net for a clock. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void prove_line(CpRcCircuit *c, uint32_t net, CpRecogKind kind)
{
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_LINE + (uint32_t)SLOT_LINE, cp_rc_item_net(net));
    if (kind == CP_RECOG_CLOCK) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PLANE + (uint32_t)SLOT_LINE,
                           cp_rc_item_net(cp_rc_return_net(c, &net, 1U)));
    }
}

static void propose_line(CpRcCircuit *c, CpRecogKind kind)
{
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_LINE + (uint32_t)SLOT_LINE);
    if (kind == CP_RECOG_CLOCK) {
        cp_rc_draft_propose(c, CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "The clock is away from the board edge.");
        cp_rc_draft_propose(c, CP_OBL_CRITICAL_LAYERS, "The clock uses few layers.");
        cp_rc_draft_propose(c, CP_OBL_RETURN_PLANE_CROSSINGS,
                            "The trace does not cross a split of its plane.");
        cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, (uint32_t)CP_RC_SLOT_PLANE + (uint32_t)SLOT_LINE);
        cp_rc_draft_propose(c, CP_OBL_CRITICAL_SPACING, "The clock is away from other signals.");
        cp_rc_draft_propose(c, CP_OBL_RETURN_MISSING_GROUND_VIA, "Each layer change has a ground via.");
        cp_rc_draft_propose(c, CP_OBL_RETURN_GROUND_VIA_DISTANCE,
                            "Each ground via is close to the layer change of the clock.");
    } else {
        cp_rc_draft_propose(c, CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, "The reset is away from the board edge.");
        cp_rc_draft_propose(c, CP_OBL_RETURN_PLANE_CROSSINGS,
                            "The trace does not cross a split of its plane.");
    }
}

/* ---- Crystals ---------------------------------------------------------- */

typedef struct {
    uint32_t part;
    uint32_t nets[2];
    uint32_t pads[2];
    uint32_t pins[2];  /* The pins of the chip. */
    uint32_t loads[2]; /* The load capacitors. */
    uint32_t ground;   /* The ground net at the load capacitors, the case or the module. */
    uint32_t supply;   /* The supply net of an oscillator module. */
    size_t net_count;
    bool named;
    bool module;       /* An oscillator with a supply. */
    bool pins_named;   /* The pins of the IC have the names of an oscillator. */
    bool two_outputs;  /* An oscillator module with a differential output. */
    bool two_grounds;  /* The case and the load capacitors do not have one ground net. */
    bool more_loads[2];   /* More than an obligation can name. */
    bool more_connectors; /* The same for the connectors. */
    uint32_t traces;      /* The number of the nets between the oscillator and the chip. */
} Crystal;

/* The next load capacitor on a net from the pad at the place at, or
 * CP_BOARD_NONE. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t load_capacitor(const CpRcCircuit *c, uint32_t net, uint32_t *at, uint32_t *ground)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = *at; i < pads; ++i) {
        *at = i + 1U;
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        uint32_t other = cp_rc_class_of(c, part) == CP_RC_PART_CAPACITOR
            ? cp_rc_part_across(c, part, net) : CP_BOARD_NONE;
        if (cp_rc_net_class(c, other) == CP_RC_NET_GROUND) {
            *ground = other;
            return part;
        }
    }
    return CP_BOARD_NONE;
}

/* A pin for the supply. The supply of an oscillator often has a filter, so the
 * net can have a name that no rule knows. */
static bool is_supply_pin(const CpRcCircuit *c, uint32_t pad)
{
    static const uint32_t supply = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN;
    char type[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->pin_type, type);
    return (bool)(cp_rc_net_class(c, cp_rc_pad_of(c, pad)->net) == CP_RC_NET_SIGNAL
                  && (cp_text_is(type, "POWER_IN") || (cp_rc_pad_bits(c, pad) & supply) != 0U));
}

static void add_ground(Crystal *x, uint32_t net)
{
    x->two_grounds = (bool)(x->two_grounds || (x->ground != CP_BOARD_NONE && x->ground != net));
    x->ground = net;
}

/* Find the first load capacitor of a net, and the ground of each one. */
static void find_loads(const CpRcCircuit *c, Crystal *x, size_t side)
{
    uint32_t at = 0U;
    uint32_t ground = CP_BOARD_NONE;
    uint32_t pads = cp_rc_net_pads(c, x->nets[side]);
    uint32_t part = load_capacitor(c, x->nets[side], &at, &ground);
    x->loads[side] = part;
    for (uint32_t i = 0U; i < pads && part != CP_BOARD_NONE; ++i) {
        add_ground(x, ground);
        part = load_capacitor(c, x->nets[side], &at, &ground);
    }
}

/* Find the ground and the supply of the part. A supply shows an oscillator
 * module. */
static bool find_supply_nets(const CpRcCircuit *c, Crystal *x)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, x->part);
    bool supply = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (cp_rc_net_class(c, net) == CP_RC_NET_GROUND) {
            add_ground(x, net);
        }
        if (is_supply_pin(c, pad)) {
            x->supply = net;
        }
        supply = (bool)(supply || cp_rc_net_class(c, net) == CP_RC_NET_SUPPLY);
    }
    return (bool)(supply || x->supply != CP_BOARD_NONE);
}

/* Collect the signal nets of the part. */
static void collect_nets(const CpRcCircuit *c, Crystal *x)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, x->part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        char name[CP_NAME_CAP];
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        cp_rc_pad_function(c, pad, name);
        if (!is_signal(c, net) || net == x->supply || (x->net_count > 0U && net == x->nets[0])
            || cp_rc_name_has(name, " EN* OE* E INH* ST* VC* TRI* ")) {
            continue;
        }
        if (x->net_count < 2U) {
            x->nets[x->net_count] = net;
            x->pads[x->net_count] = pad;
        }
        x->net_count++;
    }
}

static void crystal_facts(CpRcCircuit *c, const Crystal *x, bool oscillator_pins)
{
    CpRcItem part = cp_rc_item_part(x->part);
    if (x->named) {
        cp_rc_match_fact(c, "The name or value of $1 is that of a crystal or an oscillator.", part,
                         part, part);
    }
    for (size_t i = 0U; i < x->net_count && i < 2U; ++i) {
        if (x->pins[i] != CP_BOARD_NONE) {
            cp_rc_match_fact(c, "$1 connects to $2 on $3.", part, cp_rc_item_pad(x->pins[i]),
                             cp_rc_item_net(x->nets[i]));
        }
    }
    if (oscillator_pins) {
        cp_rc_match_fact(c, "The pins have the names of an oscillator.", part, part, part);
    }
    if (x->loads[0] != CP_BOARD_NONE && x->loads[1] != CP_BOARD_NONE) {
        cp_rc_match_fact(c, "$1 and $2 are the load capacitors.", cp_rc_item_part(x->loads[0]),
                         cp_rc_item_part(x->loads[1]), part);
    }
}

/* Record the nets that belong to the oscillator but are not its copper: the output
 * and the control pins of a module, each other net of a crystal, and the net
 * between the chip and a resistor in series. */
static void prove_other_nets(CpRcCircuit *c, const Crystal *x)
{
    uint32_t nets[OTHER_NETS];
    size_t count = 0U;
    const CpBoardFootprint *fp = cp_rc_part_of(c, x->part);
    for (uint32_t i = 0U; i < fp->pad_count + 2U && count < (size_t)OTHER_NETS; ++i) {
        uint32_t pin = i < 2U ? x->pins[i] : CP_BOARD_NONE;
        uint32_t net = CP_BOARD_NONE;
        if (i >= 2U) {
            net = cp_rc_pad_of(c, fp->first_pad + i - 2U)->net;
        } else if (pin != CP_BOARD_NONE && i < x->net_count) {
            net = cp_rc_pad_of(c, pin)->net;
        }
        bool known = (bool)(net == CP_BOARD_NONE || cp_rc_net_class(c, net) != CP_RC_NET_SIGNAL
                            || (!x->module && (net == x->nets[0] || net == x->nets[1])));
        for (size_t k = 0U; k < count && !known; ++k) {
            known = (bool)(nets[k] == net);
        }
        if (!known) {
            nets[count] = net;
            count++;
            cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_SERVED + (uint32_t)SLOT_OTHER, cp_rc_item_net(net));
        }
    }
}

/* Record all load capacitors of one net. Return true if there are more than an obligation can
 * name. */
static bool prove_loads(CpRcCircuit *c, uint32_t net)
{
    uint32_t ground = CP_BOARD_NONE;
    uint32_t at = 0U;
    uint32_t part = load_capacitor(c, net, &at, &ground);
    for (size_t i = 0U; i < (size_t)LOADS && part != CP_BOARD_NONE; ++i) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PART, cp_rc_item_part(part));
        part = load_capacitor(c, net, &at, &ground);
    }
    return (bool)(part != CP_BOARD_NONE);
}

/* Record the connectors that a check cannot find by their reference, in the order of their
 * references. Return true if there are more than an obligation can name. */
static bool prove_connectors(CpRcCircuit *c)
{
    size_t count = 0U;
    for (uint32_t n = 0U; n < c->board->counts.footprints; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        if (cp_rc_class_of(c, part) != CP_RC_PART_CONNECTOR || cp_rc_connector_by_name(c, part)) {
            continue;
        }
        if (count == (size_t)OTHER_CONNECTORS) {
            return true;
        }
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_CONNECTOR, cp_rc_item_part(part));
        count++;
    }
    return false;
}

/* Record the nets between the oscillator and the chip. A series resistor has a second net. */
static void prove_traces(CpRcCircuit *c, Crystal *x)
{
    for (size_t i = 0U; i < x->net_count && i < 2U; ++i) {
        const uint32_t nets[2] = {x->nets[i], cp_rc_pad_of(c, x->pins[i])->net};
        for (size_t k = 0U; k < (nets[0] == nets[1] ? 1U : 2U); ++k) {
            cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_LINE + x->traces, cp_rc_item_net(nets[k]));
            x->traces++;
        }
    }
}

/* Record the objects of the oscillator. The output of a module is another trace, with the
 * obligations of a clock or of a pair. */
static void prove_crystal(CpRcCircuit *c, Crystal *x)
{
    for (size_t i = 0U; i < x->net_count && i < 2U; ++i) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PAD + (uint32_t)i, cp_rc_item_pad(x->pads[i]));
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_SERVED + (uint32_t)i, cp_rc_item_pad(x->pins[i]));
    }
    prove_traces(c, x);
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PART, cp_rc_item_part(x->part));
    for (size_t i = 0U; i < 2U && !x->module; ++i) {
        x->more_loads[i] = prove_loads(c, x->nets[i]);
    }
    for (size_t i = 0U; i < 2U && !x->module; ++i) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PART, cp_rc_item_net(x->nets[i]));
    }
    prove_other_nets(c, x);
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_CHIP, cp_rc_item_part(cp_rc_pad_of(c, x->pins[0])->footprint));
    if (!x->two_grounds) {
        uint32_t ground = x->ground != CP_BOARD_NONE ? x->ground : cp_rc_return_net(c, x->nets, x->net_count);
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PLANE, cp_rc_item_net(ground));
    }
    x->more_connectors = prove_connectors(c);
    if (x->module && x->net_count == 1U) {
        prove_line(c, x->nets[0], CP_RECOG_CLOCK);
    }
}

/* Say which objects the obligations do not name. */
static void crystal_limits(CpRcCircuit *c, const Crystal *x)
{
    for (size_t i = 0U; i < 2U; ++i) {
        if (x->more_loads[i]) {
            cp_rc_match_missing(c, "$1 has more load capacitors than the obligations name.",
                                cp_rc_item_net(x->nets[i]));
        }
    }
    if (x->more_connectors) {
        cp_rc_match_missing(c, "More connectors with an unusual reference are on the board than the obligation can name.",
                            cp_rc_item_none());
    }
}

/* The parts and nets with the oscillator copper. */
static void add_oscillator(CpRcCircuit *c)
{
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_PART);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SERVES, (uint32_t)CP_RC_SLOT_SERVED + (uint32_t)SLOT_OTHER);
}

static void propose_crystal(CpRcCircuit *c, const Crystal *x)
{
    cp_rc_draft_begin(c);
    for (uint32_t i = 0U; i < 2U; ++i) {
        cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_PAD + i);
        cp_rc_draft_proven(c, CP_OBL_ROLE_SERVES, (uint32_t)CP_RC_SLOT_SERVED + i);
    }
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_CHIP_DISTANCE, "It is close to its pins on the chip.");
    /* The straight distance to the chip does not show a detour, so each net between them also
     * has a length. */
    for (uint32_t i = 0U; i < x->traces; ++i) {
        cp_rc_draft_begin(c);
        cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_LINE + i);
        cp_rc_draft_propose(c, CP_OBL_GENERAL_TRACE_LENGTH, "The trace to the chip has no detour.");
    }
    add_oscillator(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SERVES, (uint32_t)CP_RC_SLOT_CHIP);
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_OTHER_SIDE, "Its parts are on the side of the chip.");
    add_oscillator(c);
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "It is away from the board edge.");
    cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, (uint32_t)CP_RC_SLOT_PLANE);
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "No other signal is near it.");
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
                        "It is away from the edge of its ground plane.");
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_GROUND_GAPS, "Connected ground copper is beneath it.");
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_SIGNALS_BENEATH, "No other signal is beneath it.");
    add_oscillator(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_AWAY_FROM, (uint32_t)CP_RC_SLOT_CONNECTOR);
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "It is away from the connectors.");
}

/* An oscillator module has a supply, a ground and one output, or two outputs
 * for a differential clock. */
static bool pick_output(const CpRcCircuit *c, Crystal *x)
{
    static const uint32_t output = (uint32_t)CP_RC_PIN_POWER_OUT | (uint32_t)CP_RC_PIN_CLOCK;
    size_t outputs = 0U;
    size_t found = 0U;
    for (size_t i = x->net_count; i > 0U && x->net_count <= 2U; --i) {
        if (x->net_count == 1U || (cp_rc_pad_bits(c, x->pads[i - 1U]) & output) != 0U) {
            found = i - 1U;
            outputs++;
        }
    }
    x->two_outputs = (bool)(outputs == 2U);
    if (outputs == 1U) {
        x->nets[0] = x->nets[found];
        x->pads[0] = x->pads[found];
        x->net_count = 1U;
    }
    return (bool)(outputs > 0U);
}

/* Find the pins of the chip. Return true if all of them have the names of an
 * oscillator. */
static bool find_chip_pins(const CpRcCircuit *c, Crystal *x)
{
    bool named = true;
    for (size_t i = 0U; i < x->net_count && i < 2U; ++i) {
        uint32_t series = CP_BOARD_NONE;
        x->pins[i] = cp_rc_chip_pin(c, x->nets[i], (uint32_t)CP_RC_PIN_OSCILLATOR, x->part, &series);
        if (x->pins[i] == CP_BOARD_NONE) {
            named = false;
            x->pins[i] = cp_rc_chip_pin(c, x->nets[i], 0U, x->part, &series);
        }
    }
    return named;
}

/* True if each signal net goes to the same IC. */
static bool reaches_chip(const CpRcCircuit *c, const Crystal *x)
{
    return (bool)(x->pins[0] != CP_BOARD_NONE
                  && (x->net_count == 1U
                      || (x->pins[1] != CP_BOARD_NONE
                          && cp_rc_pad_of(c, x->pins[0])->footprint
                              == cp_rc_pad_of(c, x->pins[1])->footprint)));
}

/* True if the part has a pad on a signal net of the crystal, also behind a resistor in
 * series. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool on_side(const CpRcCircuit *c, const Crystal *x, uint32_t part, size_t side)
{
    return (bool)(cp_rc_part_pad_on(c, part, x->nets[side]) != CP_BOARD_NONE
                  || cp_rc_part_pad_on(c, part, cp_rc_pad_of(c, x->pins[side])->net) != CP_BOARD_NONE);
}

/* True if no other IC on the net can be the one of the crystal. With the names of oscillator
 * pins, an IC on only one of the two nets only listens. Without them, and at the output of a
 * module, nothing shows which IC is the correct one. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool only_chip_on(const CpRcCircuit *c, const Crystal *x, uint32_t net, size_t side)
{
    uint32_t chip = cp_rc_pad_of(c, x->pins[0])->footprint;
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (part != chip && cp_rc_class_of(c, part) == CP_RC_PART_IC
            && (x->module || !x->pins_named || on_side(c, x, part, 1U - side))) {
            return false;
        }
    }
    return true;
}

static bool only_chip(const CpRcCircuit *c, const Crystal *x)
{
    for (size_t i = 0U; i < x->net_count && i < 2U; ++i) {
        if (!only_chip_on(c, x, x->nets[i], i) || !only_chip_on(c, x, cp_rc_pad_of(c, x->pins[i])->net, i)) {
            return false;
        }
    }
    return true;
}

/* The nets of a match belong to it. The two outputs of a module are a pair, and
 * the pair finder needs them. */
static void finish_crystal(CpRcCircuit *c, const Crystal *x, bool module)
{
    if (!module) {
        mark(c, x->nets[0]);
        mark(c, x->nets[1]);
    } else if (x->net_count == 1U) {
        /* The clock finder uses the nets behind a series resistor. */
        c->r->work[x->nets[0]] = (uint32_t)MARK_MODULE;
        propose_line(c, CP_RECOG_CLOCK);
    }
}

static void check_crystal(CpRcCircuit *c, uint32_t part)
{
    Crystal x = {part, {CP_BOARD_NONE, CP_BOARD_NONE}, {CP_BOARD_NONE, CP_BOARD_NONE},
                 {CP_BOARD_NONE, CP_BOARD_NONE}, {CP_BOARD_NONE, CP_BOARD_NONE}, CP_BOARD_NONE,
                 CP_BOARD_NONE, 0U, false, false, false, false, false, {false, false}, false, 0U};
    char value[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->value, value);
    x.named = (bool)(cp_rc_name_contains(value, "HZ")
                     || cp_rc_part_has(c, part, " CRYSTAL* XTAL* RESONATOR* OSCILLATOR* OSC HC49* HC18 "));
    bool module = find_supply_nets(c, &x);
    x.module = module;
    collect_nets(c, &x);
    bool usable = module ? pick_output(c, &x) : (bool)(x.net_count == 2U);
    x.pins_named = (bool)(usable && find_chip_pins(c, &x));
    if (x.two_outputs && !reaches_chip(c, &x)) {
        x.net_count = 1U;
    }
    for (size_t i = 0U; usable && !module && i < 2U; ++i) {
        find_loads(c, &x, i);
    }
    bool reached = (bool)(usable && reaches_chip(c, &x));
    bool loads = (bool)(x.loads[0] != CP_BOARD_NONE && x.loads[1] != CP_BOARD_NONE);
    unsigned evidence = (x.named ? 1U : 0U) + (x.pins_named ? 1U : 0U) + (loads || module ? 1U : 0U);
    if (!cp_rc_match_begin(c, CP_RECOG_CRYSTAL, part, CP_BOARD_NONE)) {
        return;
    }
    crystal_facts(c, &x, (bool)(reached && x.pins_named));
    bool one = (bool)(reached && only_chip(c, &x));
    if (!one || evidence < 2U) {
        cp_rc_match_lacks(c, CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS,
                          one ? "$1 has no frequency, oscillator pins or load capacitors."
                              : (reached ? "The signal pins of $1 go to more than one IC."
                                 : "The signal pins of $1 do not go to one IC."),
                          cp_rc_item_part(part));
    }
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, (bool)(evidence >= 2U));
    cp_rc_match_prove(c, CP_RC_PROOF_ENDS, one);
    if (one) {
        prove_crystal(c, &x);
    }
    if (!cp_rc_match_certain(c, CP_RC_LIST_CRYSTAL)) {
        return;
    }
    crystal_limits(c, &x);
    propose_crystal(c, &x);
    finish_crystal(c, &x, module);
}

void cp_rc_find_crystals(CpRcCircuit *c)
{
    for (uint32_t n = 0U; n < c->board->counts.footprints && !c->failed; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        if (cp_rc_class_of(c, part) == CP_RC_PART_CRYSTAL) {
            check_crystal(c, part);
        }
    }
}

/* ---- Memory lanes ------------------------------------------------------ */

typedef struct {
    uint64_t memory; /* A hash of the text before "DQ", such as "DDR1_". */
    int number;
    uint32_t data[LANE_BITS];
    uint32_t extra[LANE_EXTRA]; /* Nets: strobes and mask. */
    size_t bits;
    size_t strobes;
    bool crowded; /* Two nets for one line, so the names do not say which. */
} Lane;

typedef struct {
    Lane lanes[LANES];
    size_t count;
} LaneTable;

/* The lane with this number of this memory, or NULL if the table is full. */
static Lane *lane_of(LaneTable *table, uint64_t memory, int number)
{
    static const Lane empty = {
        0U, 0,
        {CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE,
         CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE},
        {CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE}, 0U, 0U, false
    };
    for (size_t i = 0U; i < table->count; ++i) {
        if (table->lanes[i].memory == memory && table->lanes[i].number == number) {
            return &table->lanes[i];
        }
    }
    if (table->count == (size_t)LANES) {
        return NULL;
    }
    Lane *item = &table->lanes[table->count];
    *item = empty;
    item->memory = memory;
    item->number = number;
    table->count++;
    return item;
}

/* Two different nets for one line of a lane are not clear. */
static void set_line(Lane *lane, uint32_t *place, uint32_t net)
{
    lane->crowded = (bool)(lane->crowded || (*place != CP_BOARD_NONE && *place != net));
    *place = net;
}

static void set_strobe(Lane *lane, uint32_t net)
{
    if ((lane->strobes > 0U && lane->extra[0] == net) || (lane->strobes > 1U && lane->extra[1] == net)) {
        return;
    }
    if (lane->strobes == 2U) {
        lane->crowded = true;
        return;
    }
    lane->extra[lane->strobes] = net;
    lane->strobes++;
}

/* Put one pad of the memory interface in its lane. The pin name comes before
 * the net name, but the pins of an FPGA, such as "IO_L3P_T0_DQS_34", do not say
 * what the board uses them for. */
static void sort_pad(const CpRcCircuit *c, uint32_t pad, LaneTable *table)
{
    char name[CP_NAME_CAP];
    size_t start = 0U;
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    if (!is_signal(c, net)) {
        return;
    }
    cp_rc_pad_function(c, pad, name);
    if (cp_rc_name_starts(name, "IO_")
        || (cp_rc_name_data(name, &start) < 0 && cp_rc_name_lane(name, &start) < 0)) {
        cp_rc_circuit_upper(c, c->board->nets[net].name, name);
    }
    int lane = cp_rc_name_lane(name, &start);
    int data = cp_rc_name_data(name, &start);
    int number = data >= 0 ? data / (int)LANE_BITS : lane;
    if (number < 0) {
        return;
    }
    uint64_t memory = cp_board_hash_start();
    for (size_t i = 0U; i < start; ++i) {
        cp_rc_hash_word(&memory, (uint32_t)(unsigned char)name[i]);
    }
    Lane *item = lane_of(table, memory, number);
    if (item == NULL) {
        return;
    }
    if (data >= 0) {
        uint32_t *place = &item->data[data % (int)LANE_BITS];
        item->bits += *place == CP_BOARD_NONE ? 1U : 0U;
        set_line(item, place, net);
    } else if (cp_rc_name_strobe(name)) {
        set_strobe(item, net);
    } else {
        set_line(item, &item->extra[2], net);
    }
}

/* The strobe or the mask can have another text before its name than the data. Use
 * it only if no other one and no other data have the same number. */
static void join_lines(LaneTable *table, Lane *lane, bool mask)
{
    const Lane *found = NULL;
    size_t count = 0U;
    size_t others = 0U;
    for (size_t i = 0U; i < table->count; ++i) {
        Lane *item = &table->lanes[i];
        if (item == lane || item->number != lane->number) {
            continue;
        }
        others += item->bits > 0U ? 1U : 0U;
        if (mask ? item->extra[2] != CP_BOARD_NONE : item->strobes > 0U) {
            count++;
            found = item;
        }
    }
    if (count != 1U || others != 0U || found == NULL) {
        return;
    }
    if (mask) {
        lane->extra[2] = found->extra[2];
    } else {
        lane->extra[0] = found->extra[0];
        lane->extra[1] = found->extra[1];
        lane->strobes = found->strobes;
    }
    lane->crowded = (bool)(lane->crowded || found->crowded);
}

/* Another IC or connector with a pad on each data net of the lane: the one with
 * the first reference. */
static uint32_t lane_partner(const CpRcCircuit *c, uint32_t part, const Lane *lane)
{
    uint32_t best = CP_BOARD_NONE;
    uint32_t pads = cp_rc_net_pads(c, lane->data[0]);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t other = cp_rc_pad_of(c, cp_rc_net_pad(c, lane->data[0], i))->footprint;
        CpRcPartClass type = cp_rc_class_of(c, other);
        bool all = (bool)(other != part
                          && (type == CP_RC_PART_IC || type == CP_RC_PART_CONNECTOR));
        for (size_t bit = 1U; bit < (size_t)LANE_BITS && all; ++bit) {
            all = (bool)(cp_rc_part_pad_on(c, other, lane->data[bit]) != CP_BOARD_NONE);
        }
        if (all && (best == CP_BOARD_NONE || cp_rc_part_before(c, other, best))) {
            best = other;
        }
    }
    return best;
}

/* Keep only the strobes and the mask that go to the other part of the lane. A
 * line of another interface, such as "OTG_DM", can have the name of a mask. */
static void keep_lane_lines(const CpRcCircuit *c, Lane *lane, uint32_t partner)
{
    size_t strobes = 0U;
    for (size_t i = 0U; i < lane->strobes; ++i) {
        uint32_t net = lane->extra[i];
        lane->extra[i] = CP_BOARD_NONE;
        if (cp_rc_part_pad_on(c, partner, net) != CP_BOARD_NONE) {
            lane->extra[strobes] = net;
            strobes++;
        }
    }
    lane->strobes = strobes;
    if (lane->extra[2] != CP_BOARD_NONE
        && cp_rc_part_pad_on(c, partner, lane->extra[2]) == CP_BOARD_NONE) {
        lane->extra[2] = CP_BOARD_NONE;
    }
}

/* Record the nets of the lane. */
static void prove_lane(CpRcCircuit *c, const Lane *lane)
{
    for (size_t bit = 0U; bit < (size_t)LANE_BITS; ++bit) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_LINE, cp_rc_item_net(lane->data[bit]));
    }
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_MASK, cp_rc_item_net(lane->extra[2]));
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_STROBE, cp_rc_item_net(lane->extra[0]));
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_STROBE, cp_rc_item_net(lane->extra[1]));
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PLANE,
                       cp_rc_item_net(cp_rc_return_net(c, lane->data, (size_t)LANE_BITS)));
}

static void propose_lane(CpRcCircuit *c)
{
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_LINE);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_MASK);
    cp_rc_draft_propose(c, CP_OBL_IMPEDANCE_SINGLE, "The data lines of the lane have the correct impedance.");
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_STROBE);
    cp_rc_draft_propose(c, CP_OBL_MATCHING_GROUP_SPREAD, "The lines of the lane have equal lengths.");
    cp_rc_draft_propose(c, CP_OBL_MATCHING_VIA_DIFFERENCE, "The lines of the lane have equal numbers of vias.");
    cp_rc_draft_propose(c, CP_OBL_MATCHING_LAYERS, "The lines of the lane are on the same layer.");
    cp_rc_draft_propose(c, CP_OBL_RETURN_PLANE_CROSSINGS, "No line of the lane crosses a split of its plane.");
    cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, (uint32_t)CP_RC_SLOT_PLANE);
    cp_rc_draft_propose(c, CP_OBL_RETURN_MISSING_GROUND_VIA, "Each layer change of the lane has a ground via.");
    cp_rc_draft_propose(c, CP_OBL_RETURN_GROUND_VIA_DISTANCE,
                        "Each ground via is close to the layer change of the lane.");
}

/* True if one net has the names of two lines at the pins, as at a short circuit. */
static bool lane_shares_net(const Lane *lane)
{
    uint32_t nets[LANE_BITS + LANE_EXTRA];
    bool shared = false;
    for (size_t i = 0U; i < (size_t)LANE_BITS + (size_t)LANE_EXTRA; ++i) {
        nets[i] = i < (size_t)LANE_BITS ? lane->data[i] : lane->extra[i - (size_t)LANE_BITS];
        for (size_t k = 0U; k < i; ++k) {
            shared = (bool)(shared || (nets[i] != CP_BOARD_NONE && nets[i] == nets[k]));
        }
    }
    return shared;
}

static const char *lane_missing(const Lane *lane, uint32_t partner)
{
    if (lane_shares_net(lane)) {
        return "One net connects to two lines of the lane at $1.";
    }
    if (partner == CP_BOARD_NONE) {
        return "The data lines of $1 do not go directly to one other part.";
    }
    return lane->crowded ? "Two nets of $1 have the name of one line of the memory."
        : "No strobe was found for the data lines of $1.";
}

/* Write the match of a lane. A lane without all evidence waits, because the
 * names on the other IC can be better. */
static void check_lane(CpRcCircuit *c, uint32_t part, Lane *lane, bool last)
{
    for (size_t bit = 0U; bit < (size_t)LANE_BITS; ++bit) {
        if (lane->data[bit] == CP_BOARD_NONE || marked(c, lane->data[bit])) {
            return;
        }
    }
    uint32_t partner = lane_partner(c, part, lane);
    if (partner != CP_BOARD_NONE) {
        keep_lane_lines(c, lane, partner);
    }
    bool complete = (bool)(partner != CP_BOARD_NONE && lane->strobes > 0U && !lane->crowded
                           && !lane_shares_net(lane));
    if ((!complete && !last) || !cp_rc_match_begin(c, CP_RECOG_MEMORY_LANE, part, lane->data[0])) {
        return;
    }
    cp_rc_match_fact(c, "$1 has eight data lines, from $2 to $3.", cp_rc_item_part(part),
                     cp_rc_item_net(lane->data[0]), cp_rc_item_net(lane->data[LANE_BITS - 1]));
    if (lane->strobes > 0U && !lane->crowded) {
        cp_rc_match_fact(c, "$1 is the strobe of the lane.", cp_rc_item_net(lane->extra[0]),
                         cp_rc_item_none(), cp_rc_item_none());
    }
    if (partner != CP_BOARD_NONE) {
        cp_rc_match_fact(c, "All data lines go to $1.", cp_rc_item_part(partner),
                         cp_rc_item_none(), cp_rc_item_none());
    }
    if (!complete) {
        cp_rc_match_lacks(c, CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS | CP_RC_PROOF_STROBE | CP_RC_PROOF_NET,
                          lane_missing(lane, partner), cp_rc_item_part(part));
    }
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, true); /* Eight data lines have their names. */
    cp_rc_match_prove(c, CP_RC_PROOF_ENDS, (bool)(partner != CP_BOARD_NONE));
    cp_rc_match_prove(c, CP_RC_PROOF_STROBE, (bool)(lane->strobes > 0U));
    cp_rc_match_prove(c, CP_RC_PROOF_NET, (bool)(!lane->crowded && !lane_shares_net(lane)));
    if (complete) {
        prove_lane(c, lane);
    }
    if (cp_rc_match_certain(c, CP_RC_LIST_MEMORY_LANE)) {
        propose_lane(c);
        if (lane->extra[2] == CP_BOARD_NONE) {
            cp_rc_match_missing(c, "No mask line was found for the data lines of $1.",
                                cp_rc_item_part(part));
        }
    }
    for (size_t bit = 0U; bit < (size_t)LANE_BITS; ++bit) {
        mark(c, lane->data[bit]);
    }
}

static void find_lanes(CpRcCircuit *c, uint32_t part, bool last)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    LaneTable table;
    table.count = 0U;
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        sort_pad(c, fp->first_pad + i, &table);
    }
    for (size_t i = 0U; i < table.count; ++i) {
        Lane *lane = &table.lanes[i];
        if (lane->bits == (size_t)LANE_BITS && lane->strobes == 0U) {
            join_lines(&table, lane, false);
        }
        if (lane->bits == (size_t)LANE_BITS && lane->extra[2] == CP_BOARD_NONE) {
            join_lines(&table, lane, true);
        }
        check_lane(c, part, lane, last);
    }
}

/* The IC with more pads comes first: its names have the text for the memory. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool larger_part(const CpRcCircuit *c, uint32_t left, uint32_t right)
{
    uint32_t a = cp_rc_part_of(c, left)->pad_count;
    uint32_t b = cp_rc_part_of(c, right)->pad_count;
    return (bool)(a > b || (a == b && cp_rc_part_before(c, left, right)));
}

/* Put one part in its place among the parts with this gap before it. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void move_part(const CpRcCircuit *c, uint32_t list[CP_RECOG_MAX_NETS], size_t from, size_t gap)
{
    uint32_t part = list[from];
    size_t at = from;
    while (at >= gap && larger_part(c, part, list[at - gap])) {
        list[at] = list[at - gap];
        at -= gap;
    }
    list[at] = part;
}

/* Collect the ICs that can have a lane, in an order that does not depend on the
 * file. */
static size_t sort_parts(const CpRcCircuit *c, uint32_t list[CP_RECOG_MAX_NETS])
{
    size_t count = 0U;
    size_t gap = 1U;
    for (uint32_t n = 0U; n < c->board->counts.footprints; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        if (cp_rc_class_of(c, part) == CP_RC_PART_IC
            && cp_rc_part_of(c, part)->pad_count >= (uint32_t)LANE_PADS) {
            list[count] = part;
            count++;
        }
    }
    while (gap < count / (size_t)SORT_GAP) {
        gap = (gap * (size_t)SORT_GAP) + 1U;
    }
    for (; gap > 0U; gap /= (size_t)SORT_GAP) {
        for (size_t i = gap; i < count; ++i) {
            move_part(c, list, i, gap);
        }
    }
    return count;
}

void cp_rc_find_memory(CpRcCircuit *c)
{
    size_t count = sort_parts(c, c->r->more);
    for (size_t i = 0U; i < count * 2U && !c->failed; ++i) {
        find_lanes(c, c->r->more[i % count], (bool)(i >= count));
    }
}

/* ---- Clocks and resets ------------------------------------------------- */

typedef struct {
    CpRecogKind kind;
    uint32_t bit;
    uint32_t pin;  /* A pin with the name. */
    bool net_name; /* The net has the name. */
    bool slow;     /* The clock of an I2C bus. */
    uint32_t series; /* A resistor to the output of an oscillator module. */
    uint32_t first;  /* The first part at an end. */
    size_t parts;  /* ICs, connectors and oscillators at its ends, up to two. */
} Line;

static bool line_name(const char *net, CpRecogKind kind)
{
    if (kind == CP_RECOG_RESET) {
        return cp_rc_name_has(net, " RST* NRST* RESET* NRESET* MCLR* PERST* SRST* SYSRST* ");
    }
    return cp_rc_name_clock(net);
}

/* True for a pin with several functions, such as "P1.7/SCK" or the FPGA pin
 * "IO_L23P_I2C_SCLK_65". Its name does not say which of them the board uses. */
static bool has_functions(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    cp_rc_pad_function(c, pad, name);
    return (bool)(cp_rc_name_contains(name, "/") || cp_rc_name_contains(name, "{SLASH}")
                  || cp_rc_name_starts(name, "IO_"));
}

/* A pin only for the clock of an I2C, SMBus or PMBus bus. */
static bool is_slow_pin(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    cp_rc_pad_function(c, pad, name);
    return (bool)(cp_rc_name_slow_clock(name) && !has_functions(c, pad));
}

static bool is_end(const CpRcCircuit *c, uint32_t part)
{
    CpRcPartClass type = cp_rc_class_of(c, part);
    return (bool)(type == CP_RC_PART_IC || type == CP_RC_PART_CONNECTOR || type == CP_RC_PART_CRYSTAL);
}

/* The part that the line goes to: this part, or one behind this resistor. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t end_of(const CpRcCircuit *c, uint32_t net, uint32_t part)
{
    uint32_t next = cp_rc_across_resistor(c, part, net);
    uint32_t pads = next == CP_BOARD_NONE ? 0U : cp_rc_net_pads(c, next);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t other = cp_rc_pad_of(c, cp_rc_net_pad(c, next, i))->footprint;
        if (is_end(c, other)) {
            return other;
        }
    }
    return is_end(c, part) ? part : CP_BOARD_NONE;
}

/* Count the different parts, up to two. */
static void count_end(Line *line, uint32_t part)
{
    if (part != CP_BOARD_NONE && part != line->first && line->parts < (size_t)LINE_PARTS) {
        line->first = line->parts == 0U ? part : line->first;
        line->parts++;
    }
}

static void look_at_line(const CpRcCircuit *c, uint32_t net, Line *line)
{
    char name[CP_NAME_CAP];
    char full[CP_OBL_NET_CAP];
    uint32_t pads = cp_rc_net_pads(c, net);
    if (cp_board_text_copy(c->board, c->board->nets[net].name, full, sizeof full)
        && cp_rc_name_net(name, sizeof name, full)) {
        const char *member = cp_rc_name_member(name);
        line->net_name = line_name(member, line->kind);
        line->slow = (bool)(line->kind == CP_RECOG_CLOCK && cp_rc_name_slow_clock(member));
    }
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        count_end(line, end_of(c, net, part));
        uint32_t next = cp_rc_across_resistor(c, part, net);
        if (next != CP_BOARD_NONE && c->r->work[next] == (uint32_t)MARK_MODULE) {
            line->series = part;
        }
        if (line->kind == CP_RECOG_CLOCK && is_slow_pin(c, pad)) {
            line->slow = true;
        }
        if (cp_rc_class_of(c, part) == CP_RC_PART_IC && line->pin == CP_BOARD_NONE
            && (cp_rc_pad_bits(c, pad) & line->bit) != 0U
            && (line->kind != CP_RECOG_CLOCK || !has_functions(c, pad))) {
            line->pin = pad;
        }
    }
}

static void find_lines(CpRcCircuit *c, CpRecogKind kind, uint32_t bit)
{
    bool reset = (bool)(kind == CP_RECOG_RESET);
    for (uint32_t n = 0U; n < c->board->net_count && !c->failed; ++n) {
        uint32_t net = cp_rc_net_at(c, n);
        Line line = {kind, bit, CP_BOARD_NONE, false, false, CP_BOARD_NONE, CP_BOARD_NONE, 0U};
        if (!is_signal(c, net) || marked(c, net)) {
            continue;
        }
        look_at_line(c, net, &line);
        size_t needed = kind == CP_RECOG_CLOCK ? 2U : 1U;
        bool module = (bool)(kind == CP_RECOG_CLOCK && line.series != CP_BOARD_NONE);
        if ((line.pin == CP_BOARD_NONE && !line.net_name && !module) || line.slow || line.parts < needed
            || !cp_rc_match_begin(c, kind, CP_BOARD_NONE, net)) {
            continue;
        }
        if (line.pin != CP_BOARD_NONE) {
            cp_rc_match_fact(c, reset ? "$1 has the pin name of a reset."
                                : "$1 has the pin name of a clock.",
                             cp_rc_item_pad(line.pin), cp_rc_item_none(), cp_rc_item_none());
        }
        if (line.net_name) {
            cp_rc_match_fact(c, reset ? "$1 has the net name of a reset."
                                : "$1 has the net name of a clock.", cp_rc_item_net(net),
                             cp_rc_item_none(), cp_rc_item_none());
        }
        if (module) {
            cp_rc_match_fact(c, "$1 connects $2 to the output of an oscillator.",
                             cp_rc_item_part(line.series), cp_rc_item_net(net), cp_rc_item_none());
        }
        cp_rc_match_prove(c, CP_RC_PROOF_NAME, (bool)(line.pin != CP_BOARD_NONE || line.net_name || module));
        cp_rc_match_prove(c, CP_RC_PROOF_ENDS, (bool)(line.parts >= needed));
        mark(c, net);
        prove_line(c, net, kind);
        if (cp_rc_match_certain(c, reset ? CP_RC_LIST_RESET : CP_RC_LIST_CLOCK)) {
            propose_line(c, kind);
        }
    }
}

void cp_rc_find_clocks(CpRcCircuit *c)
{
    find_lines(c, CP_RECOG_CLOCK, (uint32_t)CP_RC_PIN_CLOCK);
}

void cp_rc_find_resets(CpRcCircuit *c)
{
    find_lines(c, CP_RECOG_RESET, (uint32_t)CP_RC_PIN_RESET);
}
