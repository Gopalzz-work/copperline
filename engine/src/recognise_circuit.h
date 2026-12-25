#ifndef COPPERLINE_RECOGNISE_CIRCUIT_H
#define COPPERLINE_RECOGNISE_CIRCUIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "recognise.h"

/* The parts and nets of one board, and the tools that the finders of
 * recognise_power.c, recognise_signal.c and recognise_guard.c share. */

enum {
    CP_RC_NAMED = 32
};

/* A net with an IC pin has this bit in the table of the pin bits. */
#define CP_RC_CHIP UINT32_C(0x80000000)
/* The net is a switch node of a converter. */
#define CP_RC_SWITCHED UINT32_C(0x40000000)
/* In chips: a gate driver has the return of its high output on the net. */
#define CP_RC_RETURN UINT32_C(0x20000000)
/* In chips: a resistor with a low value connects the net to ground. */
#define CP_RC_SHUNT UINT32_C(0x10000000)
/* The net has the source of a transistor whose source pin for the driver is on a net
 * with CP_RC_RETURN. */
#define CP_RC_BESIDE UINT32_C(0x08000000)

/* The conditions that a finder can prove. recognise_proof.c has the list of each circuit. */
enum {
    CP_RC_PROOF_SWITCH = 1,      /* A part or pin that switches the net. */
    CP_RC_PROOF_OUTPUT = 2,      /* The inductor goes to an output. */
    CP_RC_PROOF_ELEMENTS = 4,    /* The pins of each transistor and diode, and their direction. */
    CP_RC_PROOF_NET = 8,         /* Each part at the nets of the circuit has an explanation. */
    CP_RC_PROOF_CONTROL = 16,    /* An IC switches each transistor. */
    CP_RC_PROOF_RAIL = 32,       /* One supply has the switched current. */
    CP_RC_PROOF_LOOP = 64,       /* Each pin of the loop. */
    CP_RC_PROOF_DRIVE = 128,     /* The output for a gate. */
    CP_RC_PROOF_INPUT = 256,     /* The signal that switches the transistor. */
    CP_RC_PROOF_SUPPLY = 512,    /* The supply of the output. */
    CP_RC_PROOF_RETURN = 1024,   /* The pin where the current returns, or the ground pin. */
    CP_RC_PROOF_SWITCHES = 2048, /* The transistor switches fast. */
    CP_RC_PROOF_NAME = 4096,     /* The function of the part or net. */
    CP_RC_PROOF_ENDS = 8192,     /* The parts at the ends of the circuit. */
    CP_RC_PROOF_SHAPE = 16384,   /* The sizes of the pads. */
    CP_RC_PROOF_STROBE = 32768,
    CP_RC_PROOF_SIDES = 65536
};

/* What a proven object is in its match. The slot of an object is one of these values plus a
 * number, for example that of the loop. */
enum {
    CP_RC_SLOT_LOOP = 1U << 20U,       /* The pads of a loop in the order of the current. */
    CP_RC_SLOT_SWITCH = 2U << 20U,     /* A switch net. */
    CP_RC_SLOT_POWER = 3U << 20U,      /* A net with the current of the circuit. */
    CP_RC_SLOT_FEEDBACK = 4U << 20U,   /* The net that reads the output. */
    CP_RC_SLOT_OUTPUT = 5U << 20U,     /* A pin that reads the output directly. */
    CP_RC_SLOT_INDUCTOR = 6U << 20U,
    CP_RC_SLOT_GATE = 7U << 20U,       /* The net of a gate. */
    CP_RC_SLOT_MONITOR = 8U << 20U,    /* The pins of an IC that measures. */
    CP_RC_SLOT_PAD = 9U << 20U,        /* A pad that the obligation is about. */
    CP_RC_SLOT_SERVED = 10U << 20U,    /* The pad, part or net that it is for. */
    CP_RC_SLOT_GROUND_PAD = 11U << 20U,
    CP_RC_SLOT_PLANE = 12U << 20U,     /* The return net. */
    CP_RC_SLOT_LINE = 13U << 20U,      /* A signal net. */
    CP_RC_SLOT_STROBE = 14U << 20U,
    CP_RC_SLOT_MASK = 15U << 20U,
    CP_RC_SLOT_CONNECTOR = 16U << 20U,
    CP_RC_SLOT_PART = 17U << 20U,
    CP_RC_SLOT_CHIP = 18U << 20U,
    CP_RC_SLOT_MORE = 19U << 20U       /* There are more objects than an obligation can name. */
};

/* The lists of conditions. A kind can have more than one. */
typedef enum {
    CP_RC_LIST_CONVERTER = 0,
    CP_RC_LIST_INVERTING = 1,
    CP_RC_LIST_BRIDGE = 2,
    CP_RC_LIST_GATE_DRIVER = 3,
    CP_RC_LIST_SENSE_RESISTOR = 4,
    CP_RC_LIST_THERMAL_PAD = 5,
    CP_RC_LIST_CRYSTAL = 6,
    CP_RC_LIST_MEMORY_LANE = 7,
    CP_RC_LIST_PAIR = 8,
    CP_RC_LIST_CLOCK = 9,
    CP_RC_LIST_RESET = 10,
    CP_RC_LIST_PROTECTION = 11,
    CP_RC_LIST_CHOKE = 12,
    CP_RC_LIST_ISOLATION = 13,
    CP_RC_LIST_DECOUPLING = 14
} CpRcList;

typedef struct {
    CpRecognition *r;
    const CpBoardIndex *board;
    CpOblSet *set;
    CpError *error;
    CpRecogMatch *match; /* The match that is being written. */
    bool failed;
    uint32_t named[CP_RC_NAMED]; /* The parts that the match names. */
    size_t named_count;
    uint32_t drawn[CP_RC_NAMED]; /* The parts of the objects of the draft. */
    size_t drawn_count;
    char last_fact[CP_RECOG_FACT_CAP];
    size_t earlier;   /* The number of the obligations before this run. */
    uint32_t proven;  /* CP_RC_PROOF_ bits of the match. */
    uint32_t lacking; /* Those with a sentence that says what is missing. */
    bool judged;      /* The proof of the match is complete: no object can follow. */
    size_t cursor;    /* The place of the last object that a draft took. */
} CpRcCircuit;

/* A thing that a text or an obligation names. */
typedef struct {
    CpBoardKind kind; /* NONE is a net if index is a net. */
    uint32_t index;
} CpRcItem;

CpRcItem cp_rc_item_none(void);
CpRcItem cp_rc_item_net(uint32_t net);
CpRcItem cp_rc_item_part(uint32_t part);
CpRcItem cp_rc_item_pad(uint32_t pad);

/* Fill the tables with the fixed order. The other functions need them. */
void cp_rc_circuit_order(CpRcCircuit *c);
/* The part or net at a place in this order. Each search uses it, so the order of
 * the parts in the file has no effect. */
uint32_t cp_rc_part_at(const CpRcCircuit *c, uint32_t at);
uint32_t cp_rc_net_at(const CpRcCircuit *c, uint32_t at);

/* Fill the part and net tables. */
void cp_rc_circuit_classify(CpRcCircuit *c);

/* Fill the identities and the table of the parts by UUID. */
void cp_rc_circuit_identify(CpRcCircuit *c);
/* The identity of a part, and of a pad as a pin. */
uint64_t cp_rc_part_identity(const CpRcCircuit *c, uint32_t part);
uint64_t cp_rc_pin_identity(const CpRcCircuit *c, uint32_t pad);
uint64_t cp_rc_net_identity(const CpRcCircuit *c, uint32_t net, CpOblRole role);
/* CP_BOARD_NONE if there is no part with this UUID. */
uint32_t cp_rc_part_by_uuid(const CpRcCircuit *c, const char *uuid);

/* ---- Reading ----------------------------------------------------------- */

const CpBoardPad *cp_rc_pad_of(const CpRcCircuit *c, uint32_t pad);
const CpBoardFootprint *cp_rc_part_of(const CpRcCircuit *c, uint32_t part);
CpRcPartClass cp_rc_class_of(const CpRcCircuit *c, uint32_t part);
CpRcNetClass cp_rc_net_class(const CpRcCircuit *c, uint32_t net);
/* The name of a net without its path. A net with an automatic name of KiCad, such as
 * "Net-(U1-SW)", has an empty one. */
void cp_rc_net_name(const CpRcCircuit *c, uint32_t net, char out[CP_NAME_CAP]);
/* True for a net that connects two pads or more. */
bool cp_rc_net_real(const CpRcCircuit *c, uint32_t net);
/* The pads of a net, from 0, in the order of their parts. */
uint32_t cp_rc_net_pads(const CpRcCircuit *c, uint32_t net);
uint32_t cp_rc_net_pad(const CpRcCircuit *c, uint32_t net, uint32_t at);
/* Read the function of each pin, for cp_rc_pad_bits. */
void cp_rc_circuit_read_pins(CpRcCircuit *c);
/* The CP_RC_PIN_ bits of a pad. */
uint32_t cp_rc_pad_bits(const CpRcCircuit *c, uint32_t pad);
/* The text of a name in capitals, or empty if it is too long. */
void cp_rc_circuit_upper(const CpRcCircuit *c, CpBoardText text, char out[CP_NAME_CAP]);
/* The footprint name without its library. */
void cp_rc_part_package(const CpRcCircuit *c, uint32_t part, char out[CP_NAME_CAP]);
void cp_rc_net_label(const CpRcCircuit *c, uint32_t net, char out[CP_NAME_CAP]);
/* The first pad of a part from the pad record first with one of the bits, or
 * CP_BOARD_NONE. */
uint32_t cp_rc_part_pin(const CpRcCircuit *c, uint32_t part, uint32_t bits, uint32_t first);
/* The first pad of the part on this net, or CP_BOARD_NONE. */
uint32_t cp_rc_part_pad_on(const CpRcCircuit *c, uint32_t part, uint32_t net);
/* The net at the other end of a part with two nets, or CP_BOARD_NONE. */
uint32_t cp_rc_part_across(const CpRcCircuit *c, uint32_t part, uint32_t net);
/* The number of capacitors from a net to a ground net. */
size_t cp_rc_net_capacitors(const CpRcCircuit *c, uint32_t net);
/* True if a pad of this class of part is on the net. */
bool cp_rc_net_has_class(const CpRcCircuit *c, uint32_t net, CpRcPartClass type);
bool cp_rc_same_sheet(const CpRcCircuit *c, uint32_t left, uint32_t right);
/* The square of the distance between two pads. */
uint64_t cp_rc_pad_distance(const CpRcCircuit *c, uint32_t left, uint32_t right);
/* The width times the height of the copper of a pad. */
uint64_t cp_rc_pad_area(const CpRcCircuit *c, uint32_t pad);
/* The ground net at the other end of a capacitor on this net, or CP_BOARD_NONE. */
uint32_t cp_rc_capacitor_ground(const CpRcCircuit *c, uint32_t part, uint32_t net);

/* The names of the pins where the current of a high-side gate drive returns. */
extern const char cp_rc_high_returns[];
/* The names of the outputs for the high transistor of a half bridge. */
extern const char cp_rc_high_outputs[];
/* The names of the pins for the supply of these outputs. */
extern const char cp_rc_high_supplies[];
/* True for a gate driver of a half bridge: it has the output for the high
 * transistor or a pin for the supply of this output. */
bool cp_rc_drives_high(const CpRcCircuit *c, uint32_t part);
/* True for the return pin of the high output of a gate driver, if its name can also
 * be that of a supply. */
bool cp_rc_is_high_return(const CpRcCircuit *c, uint32_t pad);

/* What the diodes of a package do between two of its pads. */
typedef enum {
    CP_RC_DIODE_UNKNOWN = 0, /* The names do not show the diode of one of the pads. */
    CP_RC_DIODE_NONE = 1,    /* No diode connects them directly. */
    CP_RC_DIODE_FORWARD = 2, /* The anode is the first pad. */
    CP_RC_DIODE_BACK = 3     /* The anode is the second pad. */
} CpRcDiodeWay;

/* Read which pins belong to one diode. It needs the classes and the nets. */
void cp_rc_circuit_read_diodes(CpRcCircuit *c);
CpRcDiodeWay cp_rc_diode_way(const CpRcCircuit *c, uint32_t from, uint32_t to);

/* The transistors that a pin belongs to. A pin with another name between two transistors,
 * such as "MID", has the source and the drain that no other pin has. */
CpRecogRoles cp_rc_roles_of(const CpRcCircuit *c, uint32_t pad);
/* True if the names show the source or the drain of a transistor at the pin. */
bool cp_rc_roles_known(CpRecogRoles roles);
/* True if one transistor connects the two pins: one is its source, the other its drain. */
bool cp_rc_roles_joined(CpRecogRoles left, CpRecogRoles right);
/* The pin of the transistor with this gate that has one of the bits: a source, a drain or
 * a source for the driver. It is the nearest of equal pins. The part has more than one
 * gate. CP_BOARD_NONE if the names do not show the pin. */
uint32_t cp_rc_partner(const CpRcCircuit *c, uint32_t gate, uint32_t bits);

/* True if the value of a resistor is above zero and at most 1 ohm. */
bool cp_rc_low_value(const CpRcCircuit *c, uint32_t part);
/* False for a pin of a transistor that does not carry the switched current: a gate or
 * base, the source pin for the driver, and a pin with another name such as "NTC2", if the
 * part has the names of a source and a drain. The return of a driver shows the pin
 * between the two transistors of a module. */
bool cp_rc_carries_current(const CpRcCircuit *c, uint32_t pad);
/* The first pad of the part on a ground net that can carry its current, or
 * CP_BOARD_NONE. */
uint32_t cp_rc_ground_pad(const CpRcCircuit *c, uint32_t part);
/* True if the reference is that of a connector for each check: J1, P1, CN1,
 * CON1, CONN1, USB1 or JST1. X1 can also be a crystal. */
bool cp_rc_connector_by_name(const CpRcCircuit *c, uint32_t part);
/* True if the letters before the number of the reference are in the list. */
bool cp_rc_reference_has(const CpRcCircuit *c, uint32_t part, const char *list);
/* The return net of a signal on these nets: the only ground net that all their ICs,
 * connectors and oscillators have. A part without a ground net does not count. Without such a part, it is
 * the only ground net of the board. CP_BOARD_NONE if there is none or more than one. */
uint32_t cp_rc_return_net(const CpRcCircuit *c, const uint32_t *nets, size_t count);
/* True if the name of the left net comes first, in the order of its bytes. */
bool cp_rc_net_before(const CpRcCircuit *c, uint32_t left, uint32_t right);
/* The same for the references of two parts, and then for their UUIDs. */
bool cp_rc_part_before(const CpRcCircuit *c, uint32_t left, uint32_t right);
/* The position of a pad in its footprint, before the rotation. */
CpBoardPoint cp_rc_pad_own(const CpRcCircuit *c, uint32_t pad);
/* True if a pin of a transistor package has the name of another function, such as "T1" of a
 * thermistor, "NC" or "CASE". */
bool cp_rc_is_other_pin(const CpRcCircuit *c, uint32_t pad);
/* The channel of a pin: the digit or letter at the end of its name with one of
 * the bits, such as "VIN2" or "PGNDA". 0 for a pin without one. */
char cp_rc_pin_channel(const CpRcCircuit *c, uint32_t pad, uint32_t bits);

/* Which pin of a part to find. net is its net, or CP_BOARD_NONE for each net.
 * ground accepts each ground net. channel is that of a related pin, or 0. Of two
 * equal pins, the one nearer to the pad beside comes first, if there is one. */
typedef struct {
    uint32_t part;
    uint32_t net;
    bool ground;
    uint32_t bits;
    char channel;
    uint32_t beside;
} CpRcPinQuery;

/* True if the pin and the query have a channel and they are different. */
bool cp_rc_pin_other_channel(const CpRcCircuit *c, uint32_t pad, const CpRcPinQuery *query);

/* How well the pin fits: 0 without one of the bits or without a net. */
unsigned cp_rc_pin_score(const CpRcCircuit *c, uint32_t pad, const CpRcPinQuery *query);
/* The best pin: with one of the bits, of the same channel and for power. With a
 * net or ground, each pad there is better than none. CP_BOARD_NONE if there is
 * no pin. */
uint32_t cp_rc_best_pin(const CpRcCircuit *c, const CpRcPinQuery *query);

/* The signal at the other end of a resistor of at most 1 kohm, or CP_BOARD_NONE. */
uint32_t cp_rc_across_resistor(const CpRcCircuit *c, uint32_t part, uint32_t net);

/* An IC pin with one of the bits on the net, or behind one series resistor of
 * at most 1 kohm. 0 accepts each IC pin. The part avoid does not count. series
 * receives the resistor or CP_BOARD_NONE. */
uint32_t cp_rc_chip_pin(const CpRcCircuit *c, uint32_t net, uint32_t bits, uint32_t avoid,
                        uint32_t *series);
typedef enum {
    CP_RC_MEASURE_NONE = 0,
    CP_RC_MEASURE_UNCLEAR = 1, /* The names do not say which pins are correct. */
    CP_RC_MEASURE_ONE_END = 2, /* The same, but only for the end at ground. */
    CP_RC_MEASURE_FOUND = 3
} CpRcMeasure;

enum { CP_RC_MONITORS = 4 }; /* ICs that measure at one part. */

/* What to measure. The ICs in the list monitors were found before and do not
 * count. */
typedef struct {
    uint32_t part;
    uint32_t ends[2];
    uint32_t bits;
    uint32_t far_bits;
    uint32_t monitors[CP_RC_MONITORS];
    size_t monitor_count;
} CpRcMeasureQuery;

/* Find an IC with a pin at each end of the part, directly or behind one series
 * resistor. The pin at the end with fewer pads has one of the bits, and the pin
 * at the other end one of far_bits. pins has the order of the ends. If one end is
 * ground, a pin at the other end is sufficient and pins has CP_BOARD_NONE for
 * the ground. */
CpRcMeasure cp_rc_measured(const CpRcCircuit *c, const CpRcMeasureQuery *query, uint32_t pins[2]);
/* The words of a pin name in capitals, without a pad number at its end. */
void cp_rc_pad_function(const CpRcCircuit *c, uint32_t pad, char out[CP_NAME_CAP]);
/* True if the name or value of the part has one of the words. */
bool cp_rc_part_has(const CpRcCircuit *c, uint32_t part, const char *words);
bool cp_rc_part_value(const CpRcCircuit *c, uint32_t part, char out[CP_NAME_CAP]);

/* True for the name of a protection part, such as "USBLC6-2". */
bool cp_rc_protection_name(const CpRcCircuit *c, uint32_t part);
bool cp_rc_limits_voltage(const CpRcCircuit *c, uint32_t part);

/* ---- Matches ----------------------------------------------------------- */

/* Start a match. Return false after an error. name can be a part or a net. */
bool cp_rc_match_begin(CpRcCircuit *c, CpRecogKind kind, uint32_t part, uint32_t net);
/* Add one fact. "$1", "$2" and "$3" in the text are the names of the items. */
void cp_rc_match_fact(CpRcCircuit *c, const char *text, CpRcItem a, CpRcItem b, CpRcItem d);
/* Say which evidence is missing. */
void cp_rc_match_missing(CpRcCircuit *c, const char *text, CpRcItem a);
/* Each match starts as possible, and a possible match adds no obligation. Record that a
 * condition is proven. */
void cp_rc_match_prove(CpRcCircuit *c, uint32_t proof, bool proven);
/* Record an object that the rules proved, before cp_rc_match_certain. A later object is refused.
 * The objects of one slot come one after the other. */
void cp_rc_prove_object(CpRcCircuit *c, uint32_t slot, CpRcItem item);
/* The first proven object of this slot, or an item with the index CP_BOARD_NONE. */
CpRcItem cp_rc_proven_object(CpRcCircuit *c, uint32_t slot);
/* Say why the conditions of these bits are not proven. This is final. */
void cp_rc_match_lacks(CpRcCircuit *c, uint32_t proof, const char *text, CpRcItem item);
/* Make the match certain if each condition of the list is proven. Nothing else makes a
 * match certain. Return false if it stays possible: the match then says why. */
bool cp_rc_match_certain(CpRcCircuit *c, CpRcList list);

/* Add a number or a text of the board to a hash. */
void cp_rc_hash_word(uint64_t *hash, uint32_t value);
void cp_rc_hash_text(const CpRcCircuit *c, uint64_t *hash, CpBoardText text);

/* ---- Obligations ------------------------------------------------------- */

/* Give the error of a full table. */
void cp_rc_limit_error(CpRcCircuit *c, const char *message);
void cp_rc_draft_begin(CpRcCircuit *c);
/* Add all proven objects of this slot, in their order. A draft can take no other object, so an
 * obligation cannot name an object that the proof did not give. */
void cp_rc_draft_proven(CpRcCircuit *c, CpOblRole role, uint32_t slot);
/* Set the rank of the last object: the line of a pair that the net belongs to. */
void cp_rc_draft_rank(CpRcCircuit *c, uint16_t rank);
/* Add the obligation of the draft with this rule. The text is a sentence
 * after the name of the match. If two circuits need the same obligation, the
 * first one gives its texts, thus each run gives the same texts. */
void cp_rc_draft_propose(CpRcCircuit *c, CpOblRuleId rule, const char *text);
/* The two nets of a capacitor for an obligation, and the pad that it is for. The rule that
 * proves the circuit also proves which ground net is the correct one. */
typedef struct {
    uint32_t net;
    uint32_t ground;
    uint32_t pad;
} CpRcPlace;

/* The capacitor between the two nets of the place, for an obligation with this rule.
 * serves is its only object with the role SERVES, and the capacitor is its first
 * subject. If an earlier run selected a capacitor that still fits, it stays:
 * a move of parts then does not change the obligation. This is also true for an
 * obligation that an engineer removed: it then stays removed. Otherwise it is
 * the capacitor that is nearest to the pad. CP_BOARD_NONE if there is none. */
uint32_t cp_rc_select_capacitor(const CpRcCircuit *c, CpOblRuleId rule, CpRcItem serves,
                                const CpRcPlace *place);

/* ---- Finders ----------------------------------------------------------- */

void cp_rc_find_converters(CpRcCircuit *c);
void cp_rc_find_gate_drivers(CpRcCircuit *c);
void cp_rc_find_sense(CpRcCircuit *c);
void cp_rc_find_thermal(CpRcCircuit *c);
void cp_rc_find_crystals(CpRcCircuit *c);
void cp_rc_find_memory(CpRcCircuit *c);
void cp_rc_find_pairs(CpRcCircuit *c);
void cp_rc_find_protection(CpRcCircuit *c);
void cp_rc_find_isolation(CpRcCircuit *c);
void cp_rc_find_decoupling(CpRcCircuit *c);
void cp_rc_find_clocks(CpRcCircuit *c);
void cp_rc_find_resets(CpRcCircuit *c);

#endif
