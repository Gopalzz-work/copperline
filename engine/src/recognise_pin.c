#include "recognise_circuit.h"
#include "recognise_name.h"
#include "text.h"

#include <string.h>

enum { TRANSISTOR_NAMES = 12 };

/* The pins of the parts: what each pin does, and which pin of a part is the
 * correct one if several pins have the same function. */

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

/* "COM" is the power return of a gate driver. An analog switch and a relay can
 * also have a pin with this name, but they have no gate drive output. */
static bool is_power_return(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    if (part == CP_BOARD_NONE) {
        return false;
    }
    cp_rc_pad_function(c, pad, name);
    return (bool)(cp_rc_name_has(name, " COM ")
                  && cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_DRIVE, 0U) != CP_BOARD_NONE);
}

/* The names of the pins whose function the other pins of the part show. */
static const char emitters[] = " E# EMITTER# PS# C2E1 D2S1 ";
static const char driver_sources[] = " DS# KS# SS# SK# KE# EK# KELVIN* ";
static const char returns[] = " OUT~ BRIDGE~ ";

/* True if the part has a pin "G" and few different pin names. The number of its pads
 * does not show a transistor: a package can have many pads for one pin, and pads
 * without a number for the paste. */
static bool is_gated(const CpRcCircuit *c, uint32_t part)
{
    char seen[TRANSISTOR_NAMES][CP_NAME_CAP];
    char name[CP_NAME_CAP];
    size_t count = 0U;
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    if (cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_GATE, 0U) == CP_BOARD_NONE) {
        return false;
    }
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        bool known = false;
        cp_rc_pad_function(c, pad, name);
        for (size_t i = 0U; i < count; ++i) {
            known = (bool)(known || strcmp(seen[i], name) == 0);
        }
        if (!known && count == (size_t)TRANSISTOR_NAMES) {
            return false;
        }
        if (!known) {
            cp_rc_pad_function(c, pad, seen[count]);
            count++;
        }
    }
    return true;
}

/* The function of a pin of a transistor with a gate. The emitter is the return of
 * its gate, as a source. A fast transistor can have a source pin only for its
 * driver, such as "DS" or "KS". Its power source is "S" or "PS". */
static uint32_t transistor_bits(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    if (part == CP_BOARD_NONE || !c->r->parts[part].gated) {
        return 0U;
    }
    cp_rc_pad_function(c, pad, name);
    if (cp_rc_name_has(name, driver_sources) || strcmp(name, "S_K") == 0 || strcmp(name, "E_K") == 0) {
        return (uint32_t)CP_RC_PIN_DRIVER_SOURCE;
    }
    return cp_rc_name_has(name, emitters) ? (uint32_t)CP_RC_PIN_SOURCE : 0U;
}

/* True if the part has a pin with a name from each list, on two different nets. */
static bool has_two_lines(const CpRcCircuit *c, uint32_t part, const char *left, const char *right)
{
    char name[CP_NAME_CAP];
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t first = CP_BOARD_NONE; /* The pad of the first one. */
    bool found = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        if (first == CP_BOARD_NONE && cp_rc_name_has(name, left)) {
            first = pad;
        }
    }
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        found = (bool)(found || (first != CP_BOARD_NONE && cp_rc_name_has(name, right)
                                 && cp_rc_pad_of(c, pad)->net != cp_rc_pad_of(c, first)->net));
    }
    return found;
}

/* Mark the pins for alternating current: "AC/L", or the pins "L" and "N". Another
 * pin of the part on another net must also have such a name. One pin "AC" is the
 * supply of a battery charger, and one pin "L" is the switch pin of a converter. */
static void mark_mains(CpRcCircuit *c, uint32_t part)
{
    static const char alternating[] = " AC AC1 AC2 ACL ACN ";
    const bool both = has_two_lines(c, part, alternating, alternating);
    const bool wires = has_two_lines(c, part, " L ", " N ");
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    char name[CP_NAME_CAP];
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        if ((both && cp_rc_name_has(name, alternating)) || (wires && cp_rc_name_has(name, " L N "))) {
            c->r->pins[pad] = (uint32_t)CP_RC_PIN_MAINS;
        }
    }
}

/* A controller of a load switch or of an ideal diode can have "GATE" or "HGATE",
 * and "VS" is its supply then. */
static bool has_high_output(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    char name[CP_NAME_CAP];
    bool high = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count && !high; ++pad) {
        cp_rc_pad_function(c, pad, name);
        high = (bool)(cp_rc_name_has(name, cp_rc_high_outputs)
                      || cp_rc_name_has(name, " VB# HB# AHB BHB BS# BST# BOOT# BOOST# VBST# VBOOT# CBOOT# "));
    }
    return (bool)(high && cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_DRIVE, 0U) != CP_BOARD_NONE);
}

/* Some half-bridge drivers have the name "OUT" for the return of the high output.
 * They have no switch pin. */
static void mark_return(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    char name[CP_NAME_CAP];
    if (cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_SWITCH, 0U) != CP_BOARD_NONE) {
        return;
    }
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        if (cp_rc_name_has(name, returns)) {
            c->r->pins[pad] = (uint32_t)CP_RC_PIN_SWITCH;
        }
    }
}

void cp_rc_circuit_read_pins(CpRcCircuit *c)
{
    for (uint32_t pad = 0U; pad < c->board->counts.pads; ++pad) {
        c->r->pins[pad] = read_bits(c, pad);
    }
    for (uint32_t part = 0U; part < c->board->counts.footprints; ++part) {
        c->r->parts[part].gated = is_gated(c, part);
    }
    for (uint32_t pad = 0U; pad < c->board->counts.pads; ++pad) {
        if (is_power_return(c, pad)) {
            c->r->pins[pad] |= (uint32_t)CP_RC_PIN_GROUND;
        }
        c->r->pins[pad] |= transistor_bits(c, pad);
    }
    for (uint32_t part = 0U; part < c->board->counts.footprints; ++part) {
        mark_mains(c, part);
        c->r->parts[part].high = has_high_output(c, part);
        if (c->r->parts[part].high) {
            mark_return(c, part);
        }
        c->r->parts[part].drives = (bool)(cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_DRIVE, 0U)
                                          != CP_BOARD_NONE);
        c->r->parts[part].floating = (bool)(c->r->parts[part].high
            && cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_SWITCH, 0U) == CP_BOARD_NONE);
    }
}

/* ---- The best pin of a part -------------------------------------------- */

/* The channel in one name: usually the digit or letter at its end, or 0. */
static char word_channel(char word[CP_RC_WORD_CAP], uint32_t bits)
{
    size_t len = 0U;
    /* The channel comes first in "ALO" and "ALS". */
    if (cp_rc_name_has(word, " AHO ALO AHB AHS ALS BHO BLO BHB BHS BLS ")) {
        return word[0];
    }
    while (word[len] != '\0') {
        len++;
    }
    if (len < 2U) {
        return '\0';
    }
    char last = word[len - 1U];
    if (last == 'N' && word[len - 2U] == 'I') {
        return '\0'; /* "VIN" is one word. */
    }
    if (last >= '0' && last <= '9') {
        /* "3V3" is a voltage. */
        bool voltage = (bool)(len > 2U && word[len - 2U] == 'V' && word[len - 3U] >= '0'
                              && word[len - 3U] <= '9');
        if (voltage) {
            last = '\0';
        }
        return last;
    }
    if ((last < 'A' || last > 'D') && last != 'N' && last != 'P') {
        return '\0';
    }
    /* The D of "GND" is not a channel: "GN" is not a ground pin. */
    word[len - 1U] = '\0';
    if ((cp_rc_name_pin(word, "") & bits) == 0U) {
        last = '\0';
    }
    return last;
}

/* A pin can have two names, such as "S1/D2". Use the one with the function. If the
 * other pins of the part show the function, as for "E1" in "C2/E1", the name is in
 * one of the lists above. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
char cp_rc_pin_channel(const CpRcCircuit *c, uint32_t pad, uint32_t bits)
{
    char name[CP_NAME_CAP];
    char word[CP_RC_WORD_CAP];
    size_t at = 0U;
    cp_rc_pad_function(c, pad, name);
    for (size_t step = 0U; step < sizeof name && cp_rc_name_function(name, &at, word); ++step) {
        if ((cp_rc_name_pin(word, "") & bits) != 0U) {
            return word_channel(word, bits);
        }
    }
    at = 0U;
    bool marked = (bool)((cp_rc_pad_bits(c, pad) & bits) != 0U);
    for (size_t step = 0U; marked && step < sizeof name && cp_rc_name_function(name, &at, word); ++step) {
        if (cp_rc_name_has(word, emitters) || cp_rc_name_has(word, driver_sources)
            || cp_rc_name_has(word, returns)) {
            return word_channel(word, UINT32_MAX);
        }
    }
    return '\0';
}

bool cp_rc_pin_other_channel(const CpRcCircuit *c, uint32_t pad, const CpRcPinQuery *query)
{
    char own = cp_rc_pin_channel(c, pad, query->bits);
    return (bool)(own != '\0' && query->channel != '\0' && own != query->channel);
}

/* A pin of the same channel comes first, then a pin of all channels. If the query
 * has no channel, a pin without one comes first. A power
 * pin, such as "PGND", comes before a quiet pin, such as "AGND". */
unsigned cp_rc_pin_score(const CpRcCircuit *c, uint32_t pad, const CpRcPinQuery *query)
{
    char name[CP_NAME_CAP];
    unsigned score = 2U;
    if (cp_rc_pad_of(c, pad)->net == CP_BOARD_NONE || (cp_rc_pad_bits(c, pad) & query->bits) == 0U) {
        return 0U;
    }
    char own = cp_rc_pin_channel(c, pad, query->bits);
    cp_rc_pad_function(c, pad, name);
    if (own == query->channel) {
        score += 16U;
    } else if (query->channel == '\0') {
        score += 14U; /* "VIN" comes before "VINA". */
    } else if (own == '\0') {
        score += 8U;
    }
    if (name[0] == 'P' || cp_rc_name_has(name, " COM ")) {
        score += 4U;
    } else if ((name[0] != 'A' && name[0] != 'D' && name[0] != 'S')
               || cp_rc_name_has(name, " AHS ALS ")) {
        score += 2U;
    }
    return score + ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_POWER_IN) != 0U ? 1U : 0U);
}

/* The distance of two pads of a footprint, squared. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static double pads_apart(const CpRcCircuit *c, uint32_t pad, uint32_t other)
{
    CpBoardPoint a = cp_rc_pad_own(c, pad);
    CpBoardPoint b = cp_rc_pad_own(c, other);
    double x = (double)a.x - (double)b.x;
    double y = (double)a.y - (double)b.y;
    return (x * x) + (y * y);
}

/* True if two pads have the same name. Without a name, nothing shows it. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool same_function(const CpRcCircuit *c, uint32_t pad, uint32_t other)
{
    char name[CP_NAME_CAP];
    char second[CP_NAME_CAP];
    cp_rc_pad_function(c, pad, name);
    cp_rc_pad_function(c, other, second);
    return (bool)(name[0] != '\0' && cp_text_is(name, second));
}

/* The best pin, or CP_BOARD_NONE. If only pins with another function are on the
 * net and their names differ, nothing shows which one is correct. */
uint32_t cp_rc_best_pin(const CpRcCircuit *c, const CpRcPinQuery *query)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, query->part);
    static const uint32_t measures = (uint32_t)CP_RC_PIN_SENSE | (uint32_t)CP_RC_PIN_SENSE_WEAK
        | (uint32_t)CP_RC_PIN_FEEDBACK;
    bool placed = (bool)(query->ground || query->net != CP_BOARD_NONE);
    uint32_t best = CP_BOARD_NONE;
    unsigned best_score = 0U;
    bool unclear = false;
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t pad = fp->first_pad + i;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        bool there = query->ground ? (bool)(cp_rc_net_class(c, net) == CP_RC_NET_GROUND)
            : (bool)(net == query->net);
        if (placed && !there) {
            continue;
        }
        /* A pin with another function can be tied to the same net, but a pin that
         * measures there does not carry the current. */
        unsigned score = cp_rc_pin_score(c, pad, query);
        score = placed && score == 0U && (cp_rc_pad_bits(c, pad) & measures) == 0U ? 1U : score;
        unclear = (bool)(unclear || (score == 1U && best_score == 1U && !same_function(c, pad, best)));
        bool nearer = (bool)(score > 0U && score == best_score && query->beside != CP_BOARD_NONE
                             && pads_apart(c, pad, query->beside)
                                 < pads_apart(c, best, query->beside));
        if (score > best_score || nearer) {
            best = pad;
            best_score = score;
        }
    }
    return unclear && best_score == 1U ? CP_BOARD_NONE : best;
}

/* ---- Lines through one series resistor --------------------------------- */

/* The signal at the other end of a small resistor, or CP_BOARD_NONE. */
uint32_t cp_rc_across_resistor(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    uint32_t other = cp_rc_part_across(c, part, net);
    return cp_rc_net_class(c, other) == CP_RC_NET_SIGNAL && c->r->parts[part].series
        ? other : CP_BOARD_NONE;
}

/* The first IC pin with one of the bits on the net itself. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t chip_pin_on(const CpRcCircuit *c, uint32_t net, uint32_t bits, uint32_t avoid)
{
    uint32_t wanted = bits == 0U ? CP_RC_CHIP : bits;
    uint32_t pads = (c->r->chips[net] & wanted) != 0U ? cp_rc_net_pads(c, net) : 0U;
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
    uint32_t last = CP_BOARD_NONE; /* Parallel resistors: look only once. */
    *series = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        uint32_t next = part == avoid ? CP_BOARD_NONE : cp_rc_across_resistor(c, part, net);
        uint32_t pin = next == CP_BOARD_NONE || next == last ? CP_BOARD_NONE
            : chip_pin_on(c, next, bits, avoid);
        last = next == CP_BOARD_NONE ? last : next;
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
    const CpRcMeasureQuery *query;
    uint32_t part;
    uint32_t far;
    uint32_t bits;
    uint32_t far_bits;
    bool unclear; /* Two pins of the IC have the same name. */
} Measured;

/* True if a series resistor connects the net of an IC pin to the far end. A
 * second sense resistor is not such a resistor: the pin at it measures another
 * current. */
static bool leads_to(const CpRcCircuit *c, uint32_t net, const Measured *m)
{
    uint32_t pads = cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL ? cp_rc_net_pads(c, net) : 0U;
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (part != m->part && c->r->parts[part].series && !cp_rc_low_value(c, part)
            && cp_rc_part_across(c, part, net) == m->far) {
            return true;
        }
    }
    return false;
}

/* The digits of a pin name, with a 1 before them: "SENSE12+" gives 112. 0 for a
 * name without a digit. */
static uint32_t name_number(const char *name)
{
    uint32_t number = 0U;
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (name[i] >= '0' && name[i] <= '9' && number < 10000000U) {
            number = ((number == 0U ? 1U : number) * 10U) + (uint32_t)(name[i] - '0');
        }
    }
    return number;
}

static bool opposite(char a, char b)
{
    return (bool)((a == '+' && b == '-') || (a == '-' && b == '+') || (a == 'P' && b == 'N')
                  || (a == 'N' && b == 'P'));
}

/* True for the two inputs of one channel, such as "SENSE1+" and "SENSE1-". */
static bool are_pair(const char *a, const char *b)
{
    size_t signs = 0U;
    size_t i = 0U;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i] && !opposite(a[i], b[i])) {
            return false;
        }
        signs += a[i] != b[i] ? 1U : 0U;
        i++;
    }
    return (bool)(a[i] == b[i] && signs == 1U);
}

static bool is_channel_letter(char c)
{
    return (bool)((c >= 'A' && c <= 'D') || (c >= 'U' && c <= 'W'));
}

/* True for two names that differ in the letter of the channel, such as "AISEN"
 * and "BISEN". They can also differ in the sign. */
static bool other_letter(const char *a, const char *b)
{
    size_t letters = 0U;
    size_t i = 0U;
    while (a[i] != '\0' && b[i] != '\0') {
        bool letter = (bool)(a[i] != b[i] && is_channel_letter(a[i]) && is_channel_letter(b[i]));
        if (a[i] != b[i] && !letter && !opposite(a[i], b[i])) {
            return false;
        }
        letters += letter ? 1U : 0U;
        i++;
    }
    return (bool)(a[i] == b[i] && letters == 1U);
}

/* How well a pin at the far end fits the pin at the near end. 3: the inputs of
 * one channel, 2: the same number, 1: one of them has no number, 0: another
 * channel. A supply pin belongs to all channels. */
static unsigned pin_fit(const char *near, const char *far, bool sense)
{
    uint32_t a = name_number(near);
    uint32_t b = name_number(far);
    if (sense && are_pair(near, far)) {
        return 3U;
    }
    if (sense && other_letter(near, far)) {
        return 0U;
    }
    if (a == b) {
        return 2U;
    }
    return a == 0U || b == 0U || !sense ? 1U : 0U;
}

/* The other pins of the IC with the same name as this pin. */
typedef struct {
    bool any;
    bool other_net;
} Twins;

static Twins find_twins(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    char other[CP_NAME_CAP];
    Twins twins = {false, false};
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, pad)->footprint);
    cp_rc_pad_function(c, pad, name);
    for (uint32_t i = fp->first_pad; i < fp->first_pad + fp->pad_count; ++i) {
        cp_rc_pad_function(c, i, other);
        if (i != pad && cp_text_is(name, other)) {
            twins.any = true;
            twins.other_net = (bool)(twins.other_net
                                     || cp_rc_pad_of(c, i)->net != cp_rc_pad_of(c, pad)->net);
        }
    }
    return twins;
}

/* Two amplifiers in one IC can have the same names: "+", "-", "+" and "-". Then
 * no name says which pins are one amplifier, unless all equal names are on one
 * net. */
static bool is_unclear(const CpRcCircuit *c, uint32_t near, uint32_t far)
{
    Twins a = find_twins(c, near);
    Twins b = find_twins(c, far);
    return (bool)(a.any && b.any && (a.other_net || b.other_net));
}

/* The pin of this IC at the far end. If the IC has the other input of the same
 * channel, no other sense pin is correct. */
static uint32_t far_pin(const CpRcCircuit *c, uint32_t near, const Measured *m)
{
    static const uint32_t senses = (uint32_t)CP_RC_PIN_SENSE | (uint32_t)CP_RC_PIN_SENSE_WEAK;
    const CpBoardFootprint *fp = cp_rc_part_of(c, cp_rc_pad_of(c, near)->footprint);
    char name[CP_NAME_CAP];
    char other[CP_NAME_CAP];
    uint32_t best = CP_BOARD_NONE;
    unsigned best_fit = 0U;
    cp_rc_pad_function(c, near, name);
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t pad = fp->first_pad + i;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (pad == near || net == CP_BOARD_NONE || (cp_rc_pad_bits(c, pad) & m->far_bits) == 0U) {
            continue;
        }
        cp_rc_pad_function(c, pad, other);
        unsigned fit = pin_fit(name, other, (bool)((m->far_bits & senses) != 0U));
        bool there = (bool)(net == m->far || leads_to(c, net, m));
        if (fit > best_fit && (there || fit == 3U)) {
            best = there ? pad : CP_BOARD_NONE;
            best_fit = fit;
        } else if (fit == 3U && there && best == CP_BOARD_NONE) {
            best = pad;
        }
    }
    return best;
}

/* True for an IC that was found before. */
static bool is_known(const CpRcMeasureQuery *query, uint32_t part)
{
    for (size_t i = 0U; i < query->monitor_count; ++i) {
        if (query->monitors[i] == part) {
            return true;
        }
    }
    return false;
}

/* Look at the IC pins on one net. near receives the first pin with one of the
 * bits, and then the pin of the IC that also measures at the far end. Return
 * the pin at the far end. */
static uint32_t look_near(const CpRcCircuit *c, uint32_t net, Measured *m, uint32_t *near)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        if (part == m->part || is_known(m->query, part) || cp_rc_class_of(c, part) != CP_RC_PART_IC
            || (cp_rc_pad_bits(c, pad) & m->bits) == 0U) {
            continue;
        }
        uint32_t other = far_pin(c, pad, m);
        if (*near == CP_BOARD_NONE || other != CP_BOARD_NONE) {
            *near = pad;
        }
        if (other != CP_BOARD_NONE) {
            m->unclear = (bool)(m->bits == m->far_bits && is_unclear(c, pad, other));
            return other;
        }
    }
    return CP_BOARD_NONE;
}

CpRcMeasure cp_rc_measured(const CpRcCircuit *c, const CpRcMeasureQuery *query, uint32_t pins[2])
{
    const uint32_t *ends = query->ends;
    uint32_t part = query->part;
    bool ground = (bool)(cp_rc_net_class(c, ends[1]) == CP_RC_NET_GROUND);
    /* Start at the end with fewer pads. A ground net has the most. */
    size_t first = ground || (cp_rc_net_class(c, ends[0]) != CP_RC_NET_GROUND
                              && cp_rc_net_pads(c, ends[0]) <= cp_rc_net_pads(c, ends[1])) ? 0U : 1U;
    Measured m = {query, part, ends[1U - first], query->bits, query->far_bits, false};
    uint32_t near = CP_BOARD_NONE;
    uint32_t far = look_near(c, ends[first], &m, &near);
    uint32_t pads = far == CP_BOARD_NONE ? cp_rc_net_pads(c, ends[first]) : 0U;
    uint32_t last = CP_BOARD_NONE; /* Parallel resistors: look only once. */
    for (uint32_t i = 0U; i < pads && far == CP_BOARD_NONE; ++i) {
        uint32_t series = cp_rc_pad_of(c, cp_rc_net_pad(c, ends[first], i))->footprint;
        uint32_t next = series == part ? CP_BOARD_NONE : cp_rc_across_resistor(c, series, ends[first]);
        far = next == CP_BOARD_NONE || next == last ? CP_BOARD_NONE : look_near(c, next, &m, &near);
        last = next == CP_BOARD_NONE ? last : next;
    }
    pins[first] = near;
    pins[1U - first] = far;
    if (m.unclear) {
        /* The pin at the end that is not ground is directly on the net. */
        bool ground_far = (bool)(cp_rc_net_class(c, m.far) == CP_RC_NET_GROUND);
        pins[1U - first] = ground_far ? CP_BOARD_NONE : far;
        return ground_far ? CP_RC_MEASURE_ONE_END : CP_RC_MEASURE_UNCLEAR;
    }
    return near != CP_BOARD_NONE
            && (far != CP_BOARD_NONE || cp_rc_net_class(c, m.far) == CP_RC_NET_GROUND)
        ? CP_RC_MEASURE_FOUND : CP_RC_MEASURE_NONE;
}
