#include "recognise_circuit.h"
#include "recognise_name.h"
#include "text.h"

/* The diodes of a package: which pins belong to one diode, and which pin is its anode.
 * All rules that need a diode use this result. If the names do not show it, the pins have
 * no diode, and a circuit with them is only possible. */

enum {
    DIODES = 8,     /* In one package. */
    PIN_DIODES = 2, /* That one pin name can have, such as "K1A2". */
    TABLE_PINS = 3
};

/* One end of a diode in a pin name. The label is 0 for a name without a number. */
typedef struct {
    bool anode;
    uint32_t label;
} DiodeEnd;

/* The pin of a part. */
typedef struct {
    DiodeEnd ends[PIN_DIODES];
    size_t count;
    bool unknown; /* The name says something else. */
} DiodePin;

/* A package with a fixed pinning. The bits are the diodes of the pins 1, 2 and 3. */
typedef struct {
    const char *names;
    unsigned char anode[TABLE_PINS];
    unsigned char cathode[TABLE_PINS];
} DiodePackage;

/* KiCad gives these parts no pin names, or wrong ones: its BAV99 has the names K, A and K.
 * Sources, all from Nexperia, table "Pinning information": BAT54A, BAT54C and BAT54S,
 * 1 July 2022; BAT54W series, Rev. 3, 20 November 2012; BAV99 series, Rev. 8,
 * 18 November 2010. */
static const DiodePackage packages[] = {
    {" BAT54A BAT54AW ", {0U, 0U, 3U}, {1U, 2U, 0U}},
    {" BAT54C BAT54CW ", {1U, 2U, 0U}, {0U, 0U, 3U}},
    {" BAT54S BAT54SW BAV99 BAV99W ", {1U, 0U, 2U}, {0U, 2U, 1U}}
};

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* The number at the place at, with the digit 1 before it, or 0. */
static uint32_t read_label(const char *word, size_t *at)
{
    uint32_t label = 0U;
    while (is_digit(word[*at])) {
        label = label < 10000000U ? ((label == 0U ? 1U : label) * 10U) + (uint32_t)(word[*at] - '0') : label;
        (*at)++;
    }
    return label;
}

/* Read a word such as "A", "K2", "ANODE1" or "K1A2". */
static void read_word(const char *word, DiodePin *pin)
{
    static const char *const names[] = {"ANODE", "CATHODE", "KATHODE", "A", "K"};
    size_t at = 0U;
    while (word[at] != '\0') {
        size_t i = 0U;
        while (i < sizeof names / sizeof names[0] && !cp_rc_name_starts(word + at, names[i])) {
            i++;
        }
        if (i == sizeof names / sizeof names[0] || pin->count == (size_t)PIN_DIODES) {
            pin->unknown = true;
            return;
        }
        at += cp_rc_name_length(names[i]);
        pin->ends[pin->count].anode = (bool)(i == 0U || i == 3U);
        pin->ends[pin->count].label = read_label(word, &at);
        pin->count++;
    }
}

static DiodePin read_pin(const CpRcCircuit *c, uint32_t pad)
{
    static const DiodePin empty = {0};
    DiodePin pin = empty;
    char name[CP_NAME_CAP];
    char word[CP_RC_WORD_CAP];
    size_t at = 0U;
    cp_rc_pad_function(c, pad, name);
    for (size_t step = 0U; step < sizeof name && cp_rc_name_function(name, &at, word); ++step) {
        read_word(word, &pin);
    }
    return pin;
}

/* The pins of a package with one function, such as all anodes. */
typedef struct {
    uint32_t net;     /* Of the first pin with a net. */
    bool one_net;
    size_t blank;     /* Pins without a number. */
    size_t numbered;
} DiodeSide;

typedef struct {
    DiodeSide anodes;
    DiodeSide cathodes;
    uint32_t labels[DIODES];
    size_t count;
    bool unclear;
} DiodeNames;

static void add_label(DiodeNames *names, uint32_t label)
{
    for (size_t i = 0U; i < names->count; ++i) {
        if (names->labels[i] == label) {
            return;
        }
    }
    if (names->count == (size_t)DIODES) {
        names->unclear = true;
        return;
    }
    names->labels[names->count] = label;
    names->count++;
}

static void add_end(DiodeNames *names, DiodeEnd end, uint32_t net)
{
    DiodeSide *side = end.anode ? &names->anodes : &names->cathodes;
    side->blank += end.label == 0U ? 1U : 0U;
    side->numbered += end.label == 0U ? 0U : 1U;
    side->one_net = (bool)(side->one_net && (net == CP_BOARD_NONE || side->net == CP_BOARD_NONE
                                             || net == side->net));
    side->net = side->net == CP_BOARD_NONE ? net : side->net;
    if (end.label != 0U) {
        add_label(names, end.label);
    }
}

static DiodeNames read_names(const CpRcCircuit *c, uint32_t part)
{
    DiodeNames names = {.anodes = {.net = CP_BOARD_NONE, .one_net = true},
                        .cathodes = {.net = CP_BOARD_NONE, .one_net = true}};
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        DiodePin pin = read_pin(c, pad);
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        for (size_t i = 0U; i < pin.count && !pin.unknown; ++i) {
            add_end(&names, pin.ends[i], net);
        }
    }
    /* Pins without a number are one side of all diodes only if they are on one net. Two
     * diodes without numbers can also be in series: some names of KiCad are wrong. */
    bool mixed = (bool)((names.anodes.blank > 0U && (names.anodes.numbered > 0U || !names.anodes.one_net))
                        || (names.cathodes.blank > 0U
                            && (names.cathodes.numbered > 0U || !names.cathodes.one_net)));
    /* Two anodes and two cathodes without a number are two diodes. */
    bool pairs = (bool)(names.anodes.blank > 1U && names.cathodes.blank > 1U);
    names.unclear = (bool)(names.unclear || mixed || pairs);
    return names;
}

/* The diodes with this number, as bits. */
static unsigned char diodes_of(const DiodeNames *names, uint32_t label)
{
    if (names->count == 0U) {
        return 1U;
    }
    if (label == 0U) {
        return (unsigned char)((1U << names->count) - 1U);
    }
    for (size_t i = 0U; i < names->count; ++i) {
        if (names->labels[i] == label) {
            return (unsigned char)(1U << i);
        }
    }
    return 0U;
}

static void read_part(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    const DiodeNames names = read_names(c, part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count && !names.unclear; ++pad) {
        DiodePin pin = read_pin(c, pad);
        CpRecogRoles *own = &c->r->roles[pad];
        for (size_t i = 0U; i < pin.count && !pin.unknown; ++i) {
            unsigned char diodes = diodes_of(&names, pin.ends[i].label);
            own->anode |= pin.ends[i].anode ? diodes : 0U;
            own->cathode |= pin.ends[i].anode ? 0U : diodes;
        }
    }
}

/* The row of the table for a part with the pads 1, 2 and 3, or NULL. */
static const DiodePackage *find_package(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    char number[CP_NAME_CAP];
    const DiodePackage *found = NULL;
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    cp_rc_circuit_upper(c, fp->value, value);
    for (size_t i = 0U; i < sizeof packages / sizeof packages[0]; ++i) {
        found = cp_rc_name_has(value, packages[i].names) ? &packages[i] : found;
    }
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count && found != NULL; ++pad) {
        cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->number, number);
        found = cp_rc_name_has(number, " 1 2 3 ") && number[1] == '\0' ? found : NULL;
    }
    return found;
}

static void read_package(CpRcCircuit *c, uint32_t part, const DiodePackage *package)
{
    char number[CP_NAME_CAP];
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->number, number);
        size_t at = (size_t)(number[0] - '1');
        c->r->roles[pad].anode = package->anode[at];
        c->r->roles[pad].cathode = package->cathode[at];
    }
}

void cp_rc_circuit_read_diodes(CpRcCircuit *c)
{
    for (uint32_t part = 0U; part < c->board->counts.footprints; ++part) {
        CpRcPartClass type = cp_rc_class_of(c, part);
        const DiodePackage *package = type == CP_RC_PART_DIODE ? find_package(c, part) : NULL;
        if (package != NULL) {
            read_package(c, part, package);
        } else if (type == CP_RC_PART_DIODE || type == CP_RC_PART_TRANSISTOR) {
            read_part(c, part);
        }
    }
}

/* What the diodes of the package do between two of its pads. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
CpRcDiodeWay cp_rc_diode_way(const CpRcCircuit *c, uint32_t from, uint32_t to)
{
    CpRecogRoles a = c->r->roles[from];
    CpRecogRoles b = c->r->roles[to];
    if ((a.anode | a.cathode) == 0U || (b.anode | b.cathode) == 0U) {
        return CP_RC_DIODE_UNKNOWN;
    }
    if ((a.anode & b.cathode) != 0U) {
        return CP_RC_DIODE_FORWARD;
    }
    return (a.cathode & b.anode) != 0U ? CP_RC_DIODE_BACK : CP_RC_DIODE_NONE;
}
