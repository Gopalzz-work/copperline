#ifndef COPPERLINE_RECOGNISE_CIRCUIT_H
#define COPPERLINE_RECOGNISE_CIRCUIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "recognise.h"

/* The parts and nets of one board, and the tools that the finders of
 * recognise_power.c, recognise_signal.c and recognise_guard.c share. */

typedef struct {
    CpRecognition *r;
    const CpBoardIndex *board;
    CpOblSet *set;
    CpError *error;
    CpRecogMatch *match; /* The match that is being written. */
    bool failed;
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

/* Fill the part and net tables. */
void cp_rc_circuit_classify(CpRcCircuit *c);

/* ---- Reading ----------------------------------------------------------- */

const CpBoardPad *cp_rc_pad_of(const CpRcCircuit *c, uint32_t pad);
const CpBoardFootprint *cp_rc_part_of(const CpRcCircuit *c, uint32_t part);
CpRcPartClass cp_rc_class_of(const CpRcCircuit *c, uint32_t part);
CpRcNetClass cp_rc_net_class(const CpRcCircuit *c, uint32_t net);
/* True for a net that connects two pads or more. */
bool cp_rc_net_real(const CpRcCircuit *c, uint32_t net);
/* The pad records of a net: from 0 to pad_count - 1. */
uint32_t cp_rc_net_pads(const CpRcCircuit *c, uint32_t net);
uint32_t cp_rc_net_pad(const CpRcCircuit *c, uint32_t net, uint32_t at);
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
/* The capacitor from the net to a ground net that is nearest to the pad. The
 * capacitors on the sheet of the pad come first. CP_BOARD_NONE if there is
 * none. */
uint32_t cp_rc_nearest_capacitor(const CpRcCircuit *c, uint32_t net, uint32_t pad);

/* The first pad of the part on a ground net, or CP_BOARD_NONE. */
uint32_t cp_rc_ground_pad(const CpRcCircuit *c, uint32_t part);
/* The position of a pad in its footprint, before the rotation. */
CpBoardPoint cp_rc_pad_own(const CpRcCircuit *c, uint32_t pad);
/* An IC pin with one of the bits on the net, or behind one series resistor of
 * at most 1 kohm. 0 accepts each IC pin. The part avoid does not count. series
 * receives the resistor or CP_BOARD_NONE. */
uint32_t cp_rc_chip_pin(const CpRcCircuit *c, uint32_t net, uint32_t bits, uint32_t avoid,
                        uint32_t *series);
/* The words of a pin name in capitals, without a pad number at its end. */
void cp_rc_pad_function(const CpRcCircuit *c, uint32_t pad, char out[CP_NAME_CAP]);
/* True if the name or value of the part has one of the words. */
bool cp_rc_part_has(const CpRcCircuit *c, uint32_t part, const char *words);
bool cp_rc_part_value(const CpRcCircuit *c, uint32_t part, char out[CP_NAME_CAP]);

/* True for the name of a protection part, such as "USBLC6-2". */
bool cp_rc_protection_name(const CpRcCircuit *c, uint32_t part);

/* ---- Matches ----------------------------------------------------------- */

/* Start a match. Return false after an error. name can be a part or a net. */
bool cp_rc_match_begin(CpRcCircuit *c, CpRecogKind kind, uint32_t part, uint32_t net);
/* Add one fact. "$1", "$2" and "$3" in the text are the names of the items. */
void cp_rc_match_fact(CpRcCircuit *c, const char *text, CpRcItem a, CpRcItem b, CpRcItem d);
/* Say which evidence is missing. */
void cp_rc_match_missing(CpRcCircuit *c, const char *text, CpRcItem a);
/* Mark the match as possible: it then adds no obligations. */
void cp_rc_match_possible(CpRcCircuit *c);

/* ---- Obligations ------------------------------------------------------- */

void cp_rc_draft_begin(CpRcCircuit *c);
void cp_rc_draft_add(CpRcCircuit *c, CpOblRole role, CpRcItem item);
/* Add the obligation of the draft with this rule. The text is a sentence
 * after the name of the match. */
void cp_rc_draft_propose(CpRcCircuit *c, CpOblRuleId rule, const char *text);
/* An obligation of an earlier run with this rule and the item as the only
 * object with the role SERVES, if its parts are still on the board. Then the
 * layout of today does not select another part. Return NULL if there is none. */
const CpObligation *cp_rc_known(const CpRcCircuit *c, CpOblRuleId rule, CpRcItem serves);
/* Use the obligation of an earlier run for this match. */
void cp_rc_draft_reuse(CpRcCircuit *c, const CpObligation *item);
/* The part of the first object with the role SUBJECT, or CP_BOARD_NONE. */
uint32_t cp_rc_known_part(const CpRcCircuit *c, const CpObligation *item);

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
