#include "recognise_circuit.h"
#include "recognise_name.h"

/* The pins of the parts: what each pin does, and which pin of a part is the
 * correct one if several pins have the same function. */

/* 1000 ohm: the largest series resistor in a gate, sense or oscillator line. */
#define SERIES_MAX_MICRO UINT64_C(1000000000)

static uint32_t read_bits(const CpRcCircuit *c, uint32_t pad)
{
    char function[CP_NAME_CAP];
    char number[CP_RC_WORD_CAP];
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    if (item->function.len == 0U
        || !cp_board_text_copy(c->board, item->function, function, sizeof function)
        || !cp_board_text_copy(c->board, item->number, number, sizeof number)) {
        return 0U;
    }
    return cp_rc_name_pin(function, number);
}

void cp_rc_circuit_read_pins(CpRcCircuit *c)
{
    for (uint32_t pad = 0U; pad < c->board->counts.pads; ++pad) {
        c->r->pins[pad] = read_bits(c, pad);
    }
}

/* ---- The best pin of a part -------------------------------------------- */

char cp_rc_pin_channel(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    size_t len = 0U;
    cp_rc_pad_function(c, pad, name);
    while (name[len] != '\0') {
        len++;
    }
    if (len < 2U) {
        return '\0';
    }
    char last = name[len - 1U];
    if (last >= '0' && last <= '9') {
        return last;
    }
    if (last < 'A' || last > 'D') {
        return '\0';
    }
    /* The D of "GND" is not a channel: "GN" is not a ground pin. */
    name[len - 1U] = '\0';
    if ((cp_rc_name_pin(name, "") & cp_rc_pad_bits(c, pad)) == 0U) {
        last = '\0';
    }
    return last;
}

/* A pin of the same channel comes first, then a pin of all channels. A power
 * pin, such as "PGND", comes before a quiet pin, such as "AGND". */
unsigned cp_rc_pin_score(const CpRcCircuit *c, uint32_t pad, const CpRcPinQuery *query)
{
    char name[CP_NAME_CAP];
    char own = cp_rc_pin_channel(c, pad);
    unsigned score = 2U;
    if (cp_rc_pad_of(c, pad)->net == CP_BOARD_NONE || (cp_rc_pad_bits(c, pad) & query->bits) == 0U) {
        return 0U;
    }
    cp_rc_pad_function(c, pad, name);
    if (query->channel == '\0' || own == query->channel) {
        score += 16U;
    } else if (own == '\0') {
        score += 8U;
    }
    if (name[0] == 'P') {
        score += 4U;
    } else if (name[0] != 'A' && name[0] != 'D' && name[0] != 'S') {
        score += 2U;
    }
    return score + ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_POWER_IN) != 0U ? 1U : 0U);
}

uint32_t cp_rc_best_pin(const CpRcCircuit *c, const CpRcPinQuery *query)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, query->part);
    bool placed = (bool)(query->ground || query->net != CP_BOARD_NONE);
    uint32_t best = CP_BOARD_NONE;
    unsigned best_score = 0U;
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t pad = fp->first_pad + i;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        bool there = query->ground ? (bool)(cp_rc_net_class(c, net) == CP_RC_NET_GROUND)
            : (bool)(net == query->net);
        if (placed && !there) {
            continue;
        }
        /* A pin with another function can be tied to the same net. */
        unsigned score = cp_rc_pin_score(c, pad, query);
        score = placed && score == 0U ? 1U : score;
        if (score > best_score) {
            best = pad;
            best_score = score;
        }
    }
    return best;
}

/* ---- Lines through one series resistor --------------------------------- */

/* A resistor of at most 1 kohm. */
static bool small_resistor(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    uint64_t micro = 0U;
    return (bool)(cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR
                  && cp_rc_part_value(c, part, value) && cp_rc_value_ohms(value, &micro)
                  && micro <= SERIES_MAX_MICRO);
}

/* The signal at the other end of a small resistor, or CP_BOARD_NONE. */
static uint32_t across_resistor(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    uint32_t other = cp_rc_part_across(c, part, net);
    return cp_rc_net_class(c, other) == CP_RC_NET_SIGNAL && small_resistor(c, part)
        ? other : CP_BOARD_NONE;
}

/* An IC pin with one of the bits on the net itself. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t chip_pin_on(const CpRcCircuit *c, uint32_t net, uint32_t bits, uint32_t avoid)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        if (part != avoid && cp_rc_class_of(c, part) == CP_RC_PART_IC
            && (bits == 0U || (cp_rc_pad_bits(c, pad) & bits) != 0U)) {
            return pad;
        }
    }
    return CP_BOARD_NONE;
}

/* The same, also through one series resistor. series receives the resistor. */
uint32_t cp_rc_chip_pin(const CpRcCircuit *c, uint32_t net, uint32_t bits, uint32_t avoid,
                        uint32_t *series)
{
    uint32_t found = chip_pin_on(c, net, bits, avoid);
    uint32_t pads = found == CP_BOARD_NONE ? cp_rc_net_pads(c, net) : 0U;
    *series = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        uint32_t next = part == avoid ? CP_BOARD_NONE : across_resistor(c, part, net);
        uint32_t pin = next == CP_BOARD_NONE ? CP_BOARD_NONE
            : chip_pin_on(c, next, bits, avoid);
        if (pin != CP_BOARD_NONE) {
            *series = part;
            return pin;
        }
    }
    return found;
}

/* ---- An IC that measures at both ends of a part ------------------------ */

/* The part to measure, and the net at its far end. */
typedef struct {
    uint32_t part;
    uint32_t far;
    uint32_t bits;
    uint32_t far_bits;
} Measured;

/* True if a series resistor connects the net of an IC pin to the far end. */
static bool leads_to(const CpRcCircuit *c, uint32_t net, const Measured *m)
{
    uint32_t pads = cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL ? cp_rc_net_pads(c, net) : 0U;
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (part != m->part && small_resistor(c, part)
            && cp_rc_part_across(c, part, net) == m->far) {
            return true;
        }
    }
    return false;
}

/* The pin of this IC at the far end. */
static uint32_t far_pin(const CpRcCircuit *c, uint32_t near, const Measured *m)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, near)->footprint);
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t pad = fp->first_pad + i;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (pad != near && net != CP_BOARD_NONE && (cp_rc_pad_bits(c, pad) & m->far_bits) != 0U
            && (net == m->far || leads_to(c, net, m))) {
            return pad;
        }
    }
    return CP_BOARD_NONE;
}

/* Look at the IC pins on one net. near receives the first pin with one of the
 * bits, and then the pin of the IC that also measures at the far end. Return
 * the pin at the far end. */
static uint32_t look_near(const CpRcCircuit *c, uint32_t net, const Measured *m, uint32_t *near)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        if (part == m->part || cp_rc_class_of(c, part) != CP_RC_PART_IC
            || (cp_rc_pad_bits(c, pad) & m->bits) == 0U) {
            continue;
        }
        uint32_t other = far_pin(c, pad, m);
        if (*near == CP_BOARD_NONE || other != CP_BOARD_NONE) {
            *near = pad;
        }
        if (other != CP_BOARD_NONE) {
            return other;
        }
    }
    return CP_BOARD_NONE;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_rc_measured(const CpRcCircuit *c, uint32_t part, uint32_t bits, uint32_t far_bits,
                    uint32_t pins[2])
{
    const uint32_t *ends = c->r->parts[part].ends;
    bool ground = (bool)(cp_rc_net_class(c, ends[1]) == CP_RC_NET_GROUND);
    /* Start at the end with fewer pads. A ground net has the most. */
    size_t first = ground || (cp_rc_net_class(c, ends[0]) != CP_RC_NET_GROUND
                              && cp_rc_net_pads(c, ends[0]) <= cp_rc_net_pads(c, ends[1])) ? 0U : 1U;
    Measured m = {part, ends[1U - first], bits, far_bits};
    uint32_t near = CP_BOARD_NONE;
    uint32_t far = look_near(c, ends[first], &m, &near);
    uint32_t pads = far == CP_BOARD_NONE ? cp_rc_net_pads(c, ends[first]) : 0U;
    for (uint32_t i = 0U; i < pads && far == CP_BOARD_NONE; ++i) {
        uint32_t series = cp_rc_pad_of(c, cp_rc_net_pad(c, ends[first], i))->footprint;
        uint32_t next = series == part ? CP_BOARD_NONE : across_resistor(c, series, ends[first]);
        far = next == CP_BOARD_NONE ? CP_BOARD_NONE : look_near(c, next, &m, &near);
    }
    pins[first] = near;
    pins[1U - first] = far;
    return (bool)(near != CP_BOARD_NONE
                  && (far != CP_BOARD_NONE || cp_rc_net_class(c, m.far) == CP_RC_NET_GROUND));
}
