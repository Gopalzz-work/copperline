#include "recognise_circuit.h"
#include "recognise_name.h"
#include "text.h"

/* Crystals, memory lanes, clocks and resets. */

enum {
    LANES = 16,
    LANE_BITS = 8,
    LANE_EXTRA = 3, /* Two strobe nets and one mask net. */
    LINE_PARTS = 2,
    OTHER_CONNECTORS = 40, /* Of the 64 objects of an obligation. */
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

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void propose_line(CpRcCircuit *c, uint32_t net, CpRecogKind kind)
{
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(net));
    if (kind == CP_RECOG_CLOCK) {
        cp_rc_draft_propose(c, CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "The clock is away from the board edge.");
        cp_rc_draft_propose(c, CP_OBL_CRITICAL_LAYERS, "The clock uses few layers.");
        cp_rc_draft_propose(c, CP_OBL_RETURN_PLANE_CROSSINGS,
                            "The trace does not cross a split of its plane.");
        cp_rc_draft_add(c, CP_OBL_ROLE_REFERENCE, cp_rc_item_net(cp_rc_return_net(c, net)));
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
    uint32_t ground;   /* A ground net at the load capacitors or the case. */
    size_t net_count;
    bool named;
} Crystal;

/* The load capacitor on a net, or CP_BOARD_NONE. */
static uint32_t load_capacitor(const CpRcCircuit *c, uint32_t net, uint32_t *ground)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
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

/* Collect the signal nets of the part. A supply net shows an oscillator
 * module. */
static bool collect_nets(const CpRcCircuit *c, Crystal *x)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, x->part);
    bool supply = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (cp_rc_net_class(c, net) == CP_RC_NET_GROUND) {
            x->ground = net;
        }
        supply = (bool)(supply || cp_rc_net_class(c, net) == CP_RC_NET_SUPPLY);
        char name[CP_NAME_CAP];
        cp_rc_pad_function(c, pad, name);
        if (!is_signal(c, net) || (x->net_count > 0U && net == x->nets[0])
            || cp_rc_name_has(name, " EN* OE* E INH* ST* VC* TRI* ")) {
            continue;
        }
        if (x->net_count < 2U) {
            x->nets[x->net_count] = net;
            x->pads[x->net_count] = pad;
        }
        x->net_count++;
    }
    return supply;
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

/* The parts and nets with the oscillator copper. */
static void add_oscillator(CpRcCircuit *c, const Crystal *x)
{
    cp_rc_draft_begin(c);
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_part(x->part));
    for (size_t i = 0U; i < 2U; ++i) {
        if (x->loads[i] != CP_BOARD_NONE) {
            cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_part(x->loads[i]));
        }
    }
    for (size_t i = 0U; i < 2U && x->net_count == 2U; ++i) {
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(x->nets[i]));
    }
}

/* Name the connectors that a check cannot find by their reference. */
static void add_other_connectors(CpRcCircuit *c)
{
    size_t count = 0U;
    for (uint32_t part = 0U; part < c->board->counts.footprints; ++part) {
        if (cp_rc_class_of(c, part) != CP_RC_PART_CONNECTOR || cp_rc_connector_by_name(c, part)) {
            continue;
        }
        if (count == (size_t)OTHER_CONNECTORS) {
            cp_rc_match_missing(c, "More connectors with an unusual reference are on the board than the obligation can name.",
                                cp_rc_item_none());
            return;
        }
        cp_rc_draft_add(c, CP_OBL_ROLE_AWAY_FROM, cp_rc_item_part(part));
        count++;
    }
}

static void propose_crystal(CpRcCircuit *c, const Crystal *x)
{
    uint32_t chip = cp_rc_pad_of(c, x->pins[0])->footprint;
    uint32_t ground = x->ground != CP_BOARD_NONE ? x->ground : cp_rc_return_net(c, x->nets[0]);
    cp_rc_draft_begin(c);
    for (size_t i = 0U; i < x->net_count && i < 2U; ++i) {
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_pad(x->pads[i]));
        cp_rc_draft_add(c, CP_OBL_ROLE_SERVES, cp_rc_item_pad(x->pins[i]));
    }
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_CHIP_DISTANCE, "It is close to its pins on the chip.");
    add_oscillator(c, x);
    cp_rc_draft_add(c, CP_OBL_ROLE_SERVES, cp_rc_item_part(chip));
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_OTHER_SIDE, "Its parts are on the side of the chip.");
    add_oscillator(c, x);
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, "It is away from the board edge.");
    cp_rc_draft_add(c, CP_OBL_ROLE_REFERENCE, cp_rc_item_net(ground));
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "No other signal is near it.");
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
                        "It is away from the edge of its ground plane.");
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_GROUND_GAPS, "Connected ground copper is beneath it.");
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_SIGNALS_BENEATH, "No other signal is beneath it.");
    add_oscillator(c, x);
    add_other_connectors(c);
    cp_rc_draft_propose(c, CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "It is away from the connectors.");
}

/* An oscillator module has a supply, a ground and one output. */
static bool pick_output(const CpRcCircuit *c, Crystal *x)
{
    static const uint32_t output = (uint32_t)CP_RC_PIN_POWER_OUT | (uint32_t)CP_RC_PIN_CLOCK;
    size_t found = x->net_count == 1U ? 0U : 2U;
    for (size_t i = 0U; i < x->net_count && i < 2U && x->net_count > 1U; ++i) {
        if ((cp_rc_pad_bits(c, x->pads[i]) & output) != 0U) {
            found = i;
        }
    }
    if (found > 1U) {
        return false;
    }
    x->nets[0] = x->nets[found];
    x->pads[0] = x->pads[found];
    x->net_count = 1U;
    return true;
}

static void check_crystal(CpRcCircuit *c, uint32_t part)
{
    Crystal x = {part, {CP_BOARD_NONE, CP_BOARD_NONE}, {CP_BOARD_NONE, CP_BOARD_NONE},
                 {CP_BOARD_NONE, CP_BOARD_NONE}, {CP_BOARD_NONE, CP_BOARD_NONE}, CP_BOARD_NONE,
                 0U, false};
    char value[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->value, value);
    x.named = (bool)(cp_rc_name_contains(value, "HZ")
                     || cp_rc_part_has(c, part, " CRYSTAL* XTAL* RESONATOR* OSCILLATOR* OSC HC49* HC18 "));
    bool module = collect_nets(c, &x);
    bool usable = module ? pick_output(c, &x) : (bool)(x.net_count == 2U);
    bool pins_named = true;
    for (size_t i = 0U; usable && i < x.net_count; ++i) {
        uint32_t series = CP_BOARD_NONE;
        x.pins[i] = cp_rc_chip_pin(c, x.nets[i], (uint32_t)CP_RC_PIN_OSCILLATOR, part, &series);
        if (x.pins[i] == CP_BOARD_NONE) {
            pins_named = false;
            x.pins[i] = cp_rc_chip_pin(c, x.nets[i], 0U, part, &series);
        }
        x.loads[i] = module ? CP_BOARD_NONE : load_capacitor(c, x.nets[i], &x.ground);
        if (!module) {
            mark(c, x.nets[i]);
        }
    }
    bool reached = (bool)(usable && x.pins[0] != CP_BOARD_NONE
                          && (x.net_count == 1U
                              || (x.pins[1] != CP_BOARD_NONE
                                  && cp_rc_pad_of(c, x.pins[0])->footprint
                                      == cp_rc_pad_of(c, x.pins[1])->footprint)));
    bool loads = (bool)(x.loads[0] != CP_BOARD_NONE && x.loads[1] != CP_BOARD_NONE);
    unsigned evidence = (x.named ? 1U : 0U) + (pins_named ? 1U : 0U) + (loads || module ? 1U : 0U);
    if (!cp_rc_match_begin(c, CP_RECOG_CRYSTAL, part, CP_BOARD_NONE)) {
        return;
    }
    crystal_facts(c, &x, (bool)(reached && pins_named));
    if (!reached || evidence < 2U) {
        cp_rc_match_possible(c);
        cp_rc_match_missing(c, reached ? "$1 has no frequency, oscillator pins or load capacitors."
                                : "The signal pins of $1 do not go to one IC.",
                            cp_rc_item_part(part));
        return;
    }
    propose_crystal(c, &x);
    if (module) {
        /* The clock finder uses the nets behind a series resistor. */
        c->r->work[x.nets[0]] = (uint32_t)MARK_MODULE;
        propose_line(c, x.nets[0], CP_RECOG_CLOCK);
    }
}

void cp_rc_find_crystals(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
        if (cp_rc_class_of(c, part) == CP_RC_PART_CRYSTAL) {
            check_crystal(c, part);
        }
    }
}

/* ---- Memory lanes ------------------------------------------------------ */

typedef struct {
    uint32_t data[LANE_BITS];
    uint32_t extra[LANE_EXTRA]; /* Nets: strobes and mask. */
    size_t strobes;
} Lane;

/* Put one pad of the memory interface in its lane. The pin name comes before
 * the net name. */
static void sort_pad(const CpRcCircuit *c, uint32_t pad, Lane lanes[LANES])
{
    char name[CP_NAME_CAP];
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    if (!is_signal(c, net)) {
        return;
    }
    cp_rc_pad_function(c, pad, name);
    if (cp_rc_name_data(name) < 0 && cp_rc_name_lane(name) < 0) {
        cp_rc_circuit_upper(c, c->board->nets[net].name, name);
    }
    int data = cp_rc_name_data(name);
    int lane = cp_rc_name_lane(name);
    if (data >= 0 && data < (int)LANES * (int)LANE_BITS) {
        lanes[data / (int)LANE_BITS].data[data % (int)LANE_BITS] = net;
        return;
    }
    if (lane < 0 || lane >= (int)LANES) {
        return;
    }
    Lane *item = &lanes[lane];
    if (cp_rc_name_strobe(name)) {
        bool known = (bool)(item->strobes > 0U && item->extra[0] == net);
        if (!known && item->strobes < 2U) {
            item->extra[item->strobes] = net;
            item->strobes++;
        }
    } else {
        item->extra[2] = net;
    }
}

/* Another IC or connector with a pad on each data net of the lane. */
static uint32_t lane_partner(const CpRcCircuit *c, uint32_t part, const Lane *lane)
{
    uint32_t pads = cp_rc_net_pads(c, lane->data[0]);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t other = cp_rc_pad_of(c, cp_rc_net_pad(c, lane->data[0], i))->footprint;
        CpRcPartClass type = cp_rc_class_of(c, other);
        bool all = (bool)(other != part
                          && (type == CP_RC_PART_IC || type == CP_RC_PART_CONNECTOR));
        for (size_t bit = 1U; bit < (size_t)LANE_BITS && all; ++bit) {
            all = (bool)(cp_rc_part_pad_on(c, other, lane->data[bit]) != CP_BOARD_NONE);
        }
        if (all) {
            return other;
        }
    }
    return CP_BOARD_NONE;
}

static void propose_lane(CpRcCircuit *c, const Lane *lane)
{
    cp_rc_draft_begin(c);
    for (size_t bit = 0U; bit < (size_t)LANE_BITS; ++bit) {
        cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(lane->data[bit]));
    }
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(lane->extra[2]));
    cp_rc_draft_propose(c, CP_OBL_IMPEDANCE_SINGLE, "The data lines of the lane have the correct impedance.");
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(lane->extra[0]));
    cp_rc_draft_add(c, CP_OBL_ROLE_SUBJECT, cp_rc_item_net(lane->extra[1]));
    cp_rc_draft_propose(c, CP_OBL_MATCHING_GROUP_SPREAD, "The lines of the lane have equal lengths.");
    cp_rc_draft_propose(c, CP_OBL_MATCHING_VIA_DIFFERENCE, "The lines of the lane have equal numbers of vias.");
    cp_rc_draft_propose(c, CP_OBL_MATCHING_LAYERS, "The lines of the lane are on the same layer.");
    cp_rc_draft_propose(c, CP_OBL_RETURN_PLANE_CROSSINGS, "No line of the lane crosses a split of its plane.");
    cp_rc_draft_add(c, CP_OBL_ROLE_REFERENCE, cp_rc_item_net(cp_rc_return_net(c, lane->data[0])));
    cp_rc_draft_propose(c, CP_OBL_RETURN_MISSING_GROUND_VIA, "Each layer change of the lane has a ground via.");
    cp_rc_draft_propose(c, CP_OBL_RETURN_GROUND_VIA_DISTANCE,
                        "Each ground via is close to the layer change of the lane.");
}

static void check_lane(CpRcCircuit *c, uint32_t part, const Lane *lane)
{
    for (size_t bit = 0U; bit < (size_t)LANE_BITS; ++bit) {
        if (lane->data[bit] == CP_BOARD_NONE || marked(c, lane->data[bit])) {
            return;
        }
    }
    uint32_t partner = lane_partner(c, part, lane);
    if (!cp_rc_match_begin(c, CP_RECOG_MEMORY_LANE, part, lane->data[0])) {
        return;
    }
    cp_rc_match_fact(c, "$1 has eight data lines, from $2 to $3.", cp_rc_item_part(part),
                     cp_rc_item_net(lane->data[0]), cp_rc_item_net(lane->data[LANE_BITS - 1]));
    if (lane->strobes > 0U) {
        cp_rc_match_fact(c, "$1 is the strobe of the lane.", cp_rc_item_net(lane->extra[0]),
                         cp_rc_item_none(), cp_rc_item_none());
    }
    if (partner != CP_BOARD_NONE) {
        cp_rc_match_fact(c, "All data lines go to $1.", cp_rc_item_part(partner),
                         cp_rc_item_none(), cp_rc_item_none());
    }
    if (partner == CP_BOARD_NONE || lane->strobes == 0U) {
        cp_rc_match_possible(c);
        cp_rc_match_missing(c, partner == CP_BOARD_NONE
                                ? "The data lines of $1 do not go directly to one other part."
                                : "No strobe was found for the data lines of $1.",
                            cp_rc_item_part(part));
    } else {
        propose_lane(c, lane);
    }
    for (size_t bit = 0U; bit < (size_t)LANE_BITS; ++bit) {
        mark(c, lane->data[bit]);
    }
}

static void find_lanes(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    static const Lane empty = {
        {CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE,
         CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE},
        {CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE}, 0U
    };
    Lane lanes[LANES];
    for (size_t i = 0U; i < (size_t)LANES; ++i) {
        lanes[i] = empty;
    }
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        sort_pad(c, fp->first_pad + i, lanes);
    }
    for (size_t i = 0U; i < (size_t)LANES; ++i) {
        check_lane(c, part, &lanes[i]);
    }
}

void cp_rc_find_memory(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints && !c->failed; ++part) {
        if (cp_rc_class_of(c, part) == CP_RC_PART_IC) {
            find_lanes(c, part);
        }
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

/* True for a pin with several functions, such as "P1.7/SCK". Its name does not
 * say which of them the board uses. */
static bool has_functions(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    cp_rc_pad_function(c, pad, name);
    return (bool)(cp_rc_name_contains(name, "/") || cp_rc_name_contains(name, "{SLASH}"));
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
        line->slow = cp_rc_name_has(member, " SCL~ ");
    }
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        count_end(line, end_of(c, net, part));
        uint32_t next = cp_rc_across_resistor(c, part, net);
        if (next != CP_BOARD_NONE && c->r->work[next] == (uint32_t)MARK_MODULE) {
            line->series = part;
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
    for (uint32_t net = 0U; net < c->board->net_count && !c->failed; ++net) {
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
        mark(c, net);
        propose_line(c, net, kind);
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
