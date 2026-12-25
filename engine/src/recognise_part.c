#include "recognise_circuit.h"
#include "recognise_name.h"
#include "text.h"

/* Decide what each part and net is. The reference letters are the first
 * evidence, because they are a standard of the trade. The words of the
 * footprint and the value are the second. */

enum {
    CHOKE_PADS = 4,
    CRYSTAL_PADS = 8
};

/* 1000 ohm: the largest series resistor in a gate, sense or oscillator line. */
#define SERIES_MAX_MICRO UINT64_C(1000000000)

/* 1 ohm: the largest sense resistor. */
#define SENSE_MAX_MICRO UINT64_C(1000000)

typedef struct {
    const char *letters;
    CpRcPartClass type;
} PrefixRule;

static const PrefixRule prefix_rules[] = {
    {" U IC MODULE MOD M ", CP_RC_PART_IC},
    {" R ", CP_RC_PART_RESISTOR},
    {" C ", CP_RC_PART_CAPACITOR},
    {" L ", CP_RC_PART_INDUCTOR},
    {" FB ", CP_RC_PART_BEAD},
    {" D CR ZD DZ TVS ESD VD ", CP_RC_PART_DIODE},
    {" LED ", CP_RC_PART_LED},
    {" Q ", CP_RC_PART_TRANSISTOR},
    {" Y XTAL ", CP_RC_PART_CRYSTAL},
    {" J P CN CON CONN USB JST X_CONN ", CP_RC_PART_CONNECTOR},
    {" K RL RLY ", CP_RC_PART_RELAY},
    {" F ", CP_RC_PART_FUSE},
    {" S SW BTN ", CP_RC_PART_SWITCH},
    {" JP ", CP_RC_PART_OTHER}, /* A jumper. */
    {" J* ", CP_RC_PART_CONNECTOR}
};

/* The first word of the footprint name, for a part with other letters. */
static const PrefixRule package_rules[] = {
    {" R RES ", CP_RC_PART_RESISTOR},
    {" C CP CAP ", CP_RC_PART_CAPACITOR},
    {" L IND ", CP_RC_PART_INDUCTOR},
    {" D SOD ", CP_RC_PART_DIODE},
    {" LED ", CP_RC_PART_LED},
    {" CRYSTAL XTAL ", CP_RC_PART_CRYSTAL},
    {" USB PINHEADER PINSOCKET JST CONN HDR MOLEX RJ45 ", CP_RC_PART_CONNECTOR},
    {" QFN DFN VQFN WQFN TQFN SOIC SO SOP SSOP TSSOP MSOP VSSOP HTSSOP LQFP TQFP QFP BGA LGA DIP ", CP_RC_PART_IC}
};

static void reference_letters(const CpRcCircuit *c, uint32_t part, char out[CP_NAME_CAP])
{
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->reference, out);
    size_t len = 0U;
    while (out[len] >= 'A' && out[len] <= 'Z') {
        len++;
    }
    out[len] = '\0';
}

static CpRcPartClass by_rule(const PrefixRule *rules, size_t count, const char *word)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_rc_name_has(word, rules[i].letters)) {
            return rules[i].type;
        }
    }
    return CP_RC_PART_OTHER;
}

static bool either_has(const char *package, const char *value, const char *words)
{
    return (bool)(cp_rc_name_has(package, words) || cp_rc_name_has(value, words));
}

/* Words that say more than the reference letters. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static CpRcPartClass by_words(const CpRcCircuit *c, uint32_t part, CpRcPartClass type,
                              const char *package, const char *value)
{
    uint32_t pads = cp_rc_part_of(c, part)->pad_count;
    bool choke = (bool)(either_has(package, value, " COMMONMODE CMC CHOKE* ")
                        || cp_rc_name_contains(package, "COMMON_MODE")
                        || cp_rc_name_contains(package, "COMMONMODE")
                        || cp_rc_name_contains(value, "COMMON MODE"));
    if (choke && pads >= (uint32_t)CHOKE_PADS && type != CP_RC_PART_CONNECTOR) {
        return CP_RC_PART_CHOKE;
    }
    if (type == CP_RC_PART_CONNECTOR || type == CP_RC_PART_SWITCH) {
        return type;
    }
    bool oscillates = either_has(package, value,
                                 " CRYSTAL* XTAL* RESONATOR* OSCILLATOR* OSC HC49* HC18 ");
    if (oscillates && pads <= (uint32_t)CRYSTAL_PADS && type != CP_RC_PART_CAPACITOR
        && type != CP_RC_PART_RESISTOR) {
        return CP_RC_PART_CRYSTAL;
    }
    if (type == CP_RC_PART_DIODE && either_has(package, value, " LED* ")) {
        return CP_RC_PART_LED;
    }
    if ((type == CP_RC_PART_INDUCTOR || type == CP_RC_PART_OTHER)
        && either_has(package, value, " FERRITE* BEAD* ")) {
        return CP_RC_PART_BEAD;
    }
    if (type == CP_RC_PART_OTHER || type == CP_RC_PART_INDUCTOR) {
        if (either_has(package, value, " VARISTOR* MOV ")) {
            return CP_RC_PART_VARISTOR;
        }
        if (either_has(package, value, " TRANSFORMER* TRAFO* ")) {
            return CP_RC_PART_TRANSFORMER;
        }
    }
    return type;
}

static CpRcPartClass classify_part(const CpRcCircuit *c, uint32_t part)
{
    char letters[CP_NAME_CAP];
    char package[CP_NAME_CAP];
    char value[CP_NAME_CAP];
    char word[CP_RC_WORD_CAP];
    size_t at = 0U;
    reference_letters(c, part, letters);
    cp_rc_part_package(c, part, package);
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->value, value);
    CpRcPartClass type = by_rule(prefix_rules, sizeof prefix_rules / sizeof prefix_rules[0],
                                 letters);
    bool known = (bool)(type != CP_RC_PART_OTHER
                        || cp_rc_name_has(letters, " RV RN RP TP JP H MH FID G LOGO BT BAT NT "));
    if (!known && cp_rc_name_word(package, &at, word)) {
        type = by_rule(package_rules, sizeof package_rules / sizeof package_rules[0], word);
    }
    if (cp_rc_name_has(letters, " X ") && type == CP_RC_PART_OTHER
        && cp_rc_name_contains(value, "HZ")) {
        type = CP_RC_PART_CRYSTAL;
    }
    return by_words(c, part, type, package, value);
}

/* Find the two nets of a part that connects exactly two nets. Return true if it
 * connects at least two. */
static bool find_ends(const CpRcCircuit *c, uint32_t part, uint32_t ends[2])
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    size_t count = 0U;
    ends[0] = CP_BOARD_NONE;
    ends[1] = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < fp->pad_count && count <= 2U; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        if (!cp_rc_net_real(c, net) || net == ends[0] || net == ends[1]) {
            continue;
        }
        if (count < 2U) {
            ends[count] = net;
        }
        count++;
    }
    if (count != 2U) {
        ends[0] = CP_BOARD_NONE;
        ends[1] = CP_BOARD_NONE;
    }
    return (bool)(count >= 2U);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_rc_reference_has(const CpRcCircuit *c, uint32_t part, const char *list)
{
    char letters[CP_NAME_CAP];
    reference_letters(c, part, letters);
    return cp_rc_name_has(letters, list);
}

bool cp_rc_connector_by_name(const CpRcCircuit *c, uint32_t part)
{
    return cp_rc_reference_has(c, part, " J P CN CON CONN USB JST ");
}

static bool starts_with(const CpRcCircuit *c, CpBoardText text, const char *start)
{
    char name[CP_NAME_CAP];
    cp_rc_circuit_upper(c, text, name);
    return cp_rc_name_starts(name, start);
}

const char cp_rc_high_outputs[] = " HO# AHO BHO HIDRV# HDRV# TG# UGATE# HG# HVG# GH# GATEH# DRVH# DRVHI DH# UG# ";
const char cp_rc_high_returns[] = " VS# HS# TS# ";
const char cp_rc_high_supplies[] = " VB# HB# AHB BHB BS# BST# BTST# BOOT# BOOST# VBST# VBOOT# CBOOT# ";

bool cp_rc_drives_high(const CpRcCircuit *c, uint32_t part)
{
    return c->r->parts[part].high;
}

/* "VS" is the supply if the driver has another return pin, such as "OUT". */
bool cp_rc_is_high_return(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    cp_rc_pad_function(c, pad, name);
    return (bool)(c->r->parts[cp_rc_pad_of(c, pad)->footprint].floating
                  && cp_rc_name_has(name, cp_rc_high_returns));
}

/* A net is a supply if an IC has a power pin on it and a capacitor connects it
 * to ground. A switch node also has a power pin, but usually no such capacitor.
 * The return of a high output has a transistor. Without one, "VS" is a supply. */
static bool supply_by_pins(const CpRcCircuit *c, uint32_t net)
{
    bool switched = cp_rc_net_has_class(c, net, CP_RC_PART_TRANSISTOR);
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        const CpBoardPad *item = cp_rc_pad_of(c, pad);
        if (cp_rc_class_of(c, item->footprint) == CP_RC_PART_IC
            && starts_with(c, item->pin_type, "POWER_") && (!switched || !cp_rc_is_high_return(c, pad))
            && (cp_rc_pad_bits(c, pad)
                & ((uint32_t)CP_RC_PIN_GROUND | (uint32_t)CP_RC_PIN_SWITCH)) == 0U) {
            return (bool)(cp_rc_net_capacitors(c, net) > 0U);
        }
    }
    return false;
}

/* True for a pin that takes or gives the power of its net, and not for the switch
 * pin of a converter or the return of a high-side gate driver. filtered: the net
 * has a capacitor to ground. */
static bool power_pin(const CpRcCircuit *c, uint32_t pad, bool filtered, bool switched)
{
    static const uint32_t ends = (uint32_t)CP_RC_PIN_POWER_IN | (uint32_t)CP_RC_PIN_POWER_OUT;
    uint32_t bits = cp_rc_pad_bits(c, pad);
    if ((bits & ((uint32_t)CP_RC_PIN_SWITCH | (uint32_t)CP_RC_PIN_GROUND)) != 0U
        || (switched && cp_rc_is_high_return(c, pad))) {
        return false;
    }
    if (filtered) {
        return (bool)((bits & (ends | (uint32_t)CP_RC_PIN_SUPPLY)) != 0U
                      || starts_with(c, cp_rc_pad_of(c, pad)->pin_type, "POWER_"));
    }
    return (bool)((bits & (uint32_t)CP_RC_PIN_SUPPLY) != 0U);
}

/* True for an IC pin that shows that its net is a signal. If the name starts with
 * the supply, a pin that only switches the IC on or measures the supply is
 * possible, and also a pin with an unknown name. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool signal_pin(const CpRcCircuit *c, uint32_t pad, CpRcSupplyName named)
{
    static const uint32_t power = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN
        | (uint32_t)CP_RC_PIN_POWER_OUT | (uint32_t)CP_RC_PIN_SENSE | (uint32_t)CP_RC_PIN_SENSE_WEAK;
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    char name[CP_NAME_CAP];
    if (item->function.len == 0U || named != CP_RC_SUPPLY_FIRST) {
        return (bool)(item->function.len > 0U);
    }
    cp_rc_pad_function(c, pad, name);
    if ((cp_rc_pad_bits(c, pad) & ~power) != 0U) {
        return true;
    }
    return (bool)(!starts_with(c, item->pin_type, "PASSIVE")
                  && !cp_rc_name_has(name, " EN* UV~ UVLO* OV~ SHDN* NSHDN* ")
                  && (cp_rc_pad_bits(c, pad) & power) == 0U);
}

/* A net name can have a voltage and another word: "3V3_LCD" is a supply, but
 * "LCD_D7_3V3" is a signal. The parts on the net show which one it is. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool supply_by_use(const CpRcCircuit *c, uint32_t net, CpRcSupplyName named)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    bool filtered = (bool)(cp_rc_net_capacitors(c, net) > 0U);
    bool switched = cp_rc_net_has_class(c, net, CP_RC_PART_TRANSISTOR);
    bool signal = (bool)(named == CP_RC_SUPPLY_SIGNAL);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        const CpBoardPad *item = cp_rc_pad_of(c, pad);
        CpRcPartClass type = cp_rc_class_of(c, item->footprint);
        if (type == CP_RC_PART_IC && power_pin(c, pad, filtered, switched)) {
            return true;
        }
        signal = (bool)(signal || type == CP_RC_PART_CRYSTAL
                        || (type == CP_RC_PART_IC && signal_pin(c, pad, named))
                        || (type == CP_RC_PART_TRANSISTOR
                            && (cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GATE) != 0U));
    }
    return (bool)(filtered && !signal);
}

static bool ground_by_pins(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        const CpBoardPad *item = cp_rc_pad_of(c, pad);
        if (cp_rc_class_of(c, item->footprint) == CP_RC_PART_IC
            && starts_with(c, item->pin_type, "POWER_IN")
            && (cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GROUND) != 0U) {
            return true;
        }
    }
    return false;
}

void cp_rc_net_name(const CpRcCircuit *c, uint32_t net, char out[CP_NAME_CAP])
{
    char full[CP_OBL_NET_CAP];
    out[0] = '\0';
    if (cp_board_text_copy(c->board, c->board->nets[net].name, full, sizeof full)
        && !cp_rc_name_net(out, (size_t)CP_NAME_CAP, full)) {
        out[0] = '\0';
    }
}

/* Count the capacitors to ground and join the bits of the IC pins on each net.
 * The finders ask for them often, and a net can have many pads. */
static void look_at_nets(CpRcCircuit *c)
{
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        c->r->capacitors[net] = 0U;
        c->r->chips[net] = 0U;
    }
    for (uint32_t pad = 0U; pad < c->board->counts.pads; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        if (net == CP_BOARD_NONE || part == CP_BOARD_NONE) {
            continue;
        }
        if (cp_rc_class_of(c, part) == CP_RC_PART_IC) {
            bool back = (cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_SWITCH) != 0U
                ? c->r->parts[part].drives : cp_rc_is_high_return(c, pad);
            c->r->chips[net] |= cp_rc_pad_bits(c, pad) | CP_RC_CHIP | (back ? CP_RC_RETURN : 0U);
            continue;
        }
        if (cp_rc_net_class(c, cp_rc_part_across(c, part, net)) != CP_RC_NET_GROUND) {
            continue;
        }
        if (cp_rc_class_of(c, part) == CP_RC_PART_CAPACITOR) {
            c->r->capacitors[net]++;
        } else if (cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR && cp_rc_low_value(c, part)) {
            c->r->chips[net] |= CP_RC_SHUNT;
        }
    }
}

/* True for a net with alternating current. It is not a supply, also if a capacitor
 * connects it to the protective earth. */
static bool is_alternating(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        if ((cp_rc_pad_bits(c, cp_rc_net_pad(c, net, i)) & (uint32_t)CP_RC_PIN_MAINS) != 0U) {
            return true;
        }
    }
    return false;
}

static void classify_nets(CpRcCircuit *c)
{
    char name[CP_NAME_CAP];
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        c->r->nets[net] = (unsigned char)CP_RC_NET_SIGNAL;
        cp_rc_net_name(c, net, name);
        if (cp_rc_name_ground(name) || (name[0] == '\0' && ground_by_pins(c, net))) {
            c->r->nets[net] = (unsigned char)CP_RC_NET_GROUND;
        }
    }
    look_at_nets(c);
    /* The supplies need the grounds. */
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        if (cp_rc_net_class(c, net) != CP_RC_NET_SIGNAL || is_alternating(c, net)) {
            continue;
        }
        cp_rc_net_name(c, net, name);
        CpRcSupplyName named = cp_rc_name_supply(name);
        if (named == CP_RC_SUPPLY_YES || supply_by_pins(c, net)
            || (named != CP_RC_SUPPLY_NO && supply_by_use(c, net, named))) {
            c->r->nets[net] = (unsigned char)CP_RC_NET_SUPPLY;
        }
    }
}

/* The ground net with the most pads. */
static uint32_t find_main_ground(const CpRcCircuit *c)
{
    uint32_t best = CP_BOARD_NONE;
    uint32_t most = 0U;
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        uint32_t pads = cp_rc_net_pads(c, net);
        if (cp_rc_net_class(c, net) == CP_RC_NET_GROUND
            && (pads > most || (pads == most && best != CP_BOARD_NONE
                                && cp_rc_net_before(c, net, best)))) {
            best = net;
            most = pads;
        }
    }
    return best;
}

static void count_pads(CpRcCircuit *c)
{
    CpRecogExamined *examined = &c->r->examined;
    for (uint32_t i = 0U; i < c->board->counts.pads; ++i) {
        const CpBoardPad *pad = cp_rc_pad_of(c, i);
        if (pad->net != CP_BOARD_NONE && pad->footprint != CP_BOARD_NONE
            && cp_rc_class_of(c, pad->footprint) == CP_RC_PART_IC && pad->function.len == 0U) {
            examined->pads_no_function++;
        }
    }
    examined->parts = c->board->counts.footprints;
    examined->pads = c->board->counts.pads;
    examined->nets = c->board->net_count;
}

/* A passive part that is not fitted does not connect its nets. An IC or a
 * connector that is not fitted keeps its obligations, because the layout must be
 * correct if somebody fits it later. */
static bool is_passive(CpRcPartClass type)
{
    return (bool)(type == CP_RC_PART_RESISTOR || type == CP_RC_PART_CAPACITOR
                  || type == CP_RC_PART_INDUCTOR || type == CP_RC_PART_BEAD
                  || type == CP_RC_PART_DIODE);
}

static bool is_series_resistor(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    uint64_t micro = 0U;
    return (bool)(cp_rc_class_of(c, part) == CP_RC_PART_RESISTOR
                  && cp_rc_part_value(c, part, value) && cp_rc_value_ohms(value, &micro)
                  && micro <= SERIES_MAX_MICRO);
}

void cp_rc_circuit_classify(CpRcCircuit *c)
{
    for (uint32_t n = 0U; n < c->board->counts.footprints; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        CpRecogPart *item = &c->r->parts[part];
        item->type = classify_part(c, part);
        bool fitted = (bool)((cp_rc_part_of(c, part)->attributes
                              & (uint32_t)CP_BOARD_FOOTPRINT_DNP) == 0U);
        if (!fitted && is_passive(item->type)) {
            item->type = CP_RC_PART_NOT_FITTED;
        }
        bool joins = find_ends(c, part, item->ends);
        item->series = is_series_resistor(c, part);
        if (joins && item->type == CP_RC_PART_OTHER) {
            c->r->examined.parts_unknown++;
        }
    }
    classify_nets(c);
    c->r->main_ground = find_main_ground(c);
    count_pads(c);
}

const char *cp_rc_part_class_name(CpRcPartClass type)
{
    static const char *const names[] = {
        "other", "ic", "resistor", "capacitor", "inductor", "ferrite_bead", "diode", "led",
        "transistor", "crystal", "connector", "choke", "transformer", "relay", "varistor",
        "fuse", "switch", "not_fitted"
    };
    size_t at = (size_t)type;
    return at < sizeof names / sizeof names[0] ? names[at] : "other";
}

bool cp_rc_low_value(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    uint64_t micro = 0U;
    return (bool)(cp_rc_part_value(c, part, value) && cp_rc_value_ohms(value, &micro)
                  && micro > 0U && micro <= SENSE_MAX_MICRO);
}
