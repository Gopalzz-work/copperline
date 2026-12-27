#ifndef COPPERLINE_RECOGNISE_H
#define COPPERLINE_RECOGNISE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "board_index.h"
#include "layout_obligation.h"
#include "status.h"

/* Recognise common circuits on a board and propose their obligations.
 *
 * The input is only the board: parts, pads, pin names and nets. No schematic
 * is necessary. Each match gives the facts that support it. A circuit with
 * incomplete evidence is a possible match: it says what is missing and adds no
 * obligation. This module gives no limit. A limit comes from the layout profile
 * or stays open. All obligations are marked as unconfirmed.
 * Keep docs/circuit-recognition.md in step. */

enum {
    CP_RECOG_MAX_NETS = 65536,
    CP_RECOG_MAX_PARTS = 16384,
    CP_RECOG_MAX_PADS = 262144,
    CP_RECOG_MAX_MATCHES = 6144,
    CP_RECOG_MAX_NUMBERS = 65536,
    CP_RECOG_MAX_OBJECTS = 131072,
    CP_RECOG_SEEN = 32768, /* A power of 2, above CP_OBL_MAX_OBLIGATIONS. */
    CP_RECOG_PART_TABLE = 32768, /* Twice CP_RECOG_MAX_PARTS. */
    CP_RECOG_FACTS = 12,
    CP_RECOG_FACT_CAP = 224,
    CP_RECOG_MISSING_CAP = 640 /* Several sentences. */
};

/* The order is also the order of the matches in the result. A converter is each
 * circuit with a switch node: also a half bridge for a motor. */
typedef enum {
    CP_RECOG_CONVERTER = 0,
    CP_RECOG_GATE_DRIVER = 1,
    CP_RECOG_SENSE_RESISTOR = 2,
    CP_RECOG_THERMAL_PAD = 3,
    CP_RECOG_CRYSTAL = 4,
    CP_RECOG_MEMORY_LANE = 5,
    CP_RECOG_PAIR = 6,
    CP_RECOG_CLOCK = 7,
    CP_RECOG_RESET = 8,
    CP_RECOG_PROTECTION = 9,
    CP_RECOG_ISOLATION = 10,
    CP_RECOG_DECOUPLING = 11,
    CP_RECOG_KIND_COUNT = 12
} CpRecogKind;

/* What a part is, from its reference, footprint name, value and pins. */
typedef enum {
    CP_RC_PART_OTHER = 0,
    CP_RC_PART_IC = 1,
    CP_RC_PART_RESISTOR = 2,
    CP_RC_PART_CAPACITOR = 3,
    CP_RC_PART_INDUCTOR = 4,
    CP_RC_PART_BEAD = 5,
    CP_RC_PART_DIODE = 6,
    CP_RC_PART_LED = 7,
    CP_RC_PART_TRANSISTOR = 8,
    CP_RC_PART_CRYSTAL = 9,
    CP_RC_PART_CONNECTOR = 10,
    CP_RC_PART_CHOKE = 11,
    CP_RC_PART_TRANSFORMER = 12,
    CP_RC_PART_RELAY = 13,
    CP_RC_PART_VARISTOR = 14,
    CP_RC_PART_FUSE = 15,
    CP_RC_PART_SWITCH = 16,
    CP_RC_PART_NOT_FITTED = 17 /* A passive part with the mark "do not populate". */
} CpRcPartClass;

typedef enum {
    CP_RC_NET_SIGNAL = 0,
    CP_RC_NET_GROUND = 1,
    CP_RC_NET_SUPPLY = 2
} CpRcNetClass;

/* One circuit. name is the main part, or the nets of a pair. part is
 * CP_BOARD_NONE for a match without a main part. possible is false only if each condition
 * in the list of its circuit is proven. missing says which evidence or obligation is not
 * there. The obligations are the numbers
 * from first_number. A match without numbers has possible set, or its objects
 * have no UUID or name that an obligation can use. The names in the texts come
 * from the board: they are data. */
typedef struct {
    CpRecogKind kind;
    bool possible;
    uint32_t part;
    uint32_t net;
    size_t first_number;
    size_t number_count;
    size_t fact_count;
    size_t first_object;  /* In CpRecognition.objects: the objects with a proof. */
    size_t object_count;  /* 0 for a possible match. */
    char name[CP_NAME_CAP];
    char facts[CP_RECOG_FACTS][CP_RECOG_FACT_CAP];
    char missing[CP_RECOG_MISSING_CAP];
} CpRecogMatch;

/* An object that the rules proved for a match. slot is its function in the match: a
 * CP_RC_SLOT_ value and a number. The obligations of the match take their objects only from
 * this list. */
typedef struct {
    uint32_t slot;
    CpBoardKind kind; /* NONE is a net. */
    uint32_t index;
} CpRecogObject;

/* One part. ends are the two nets of a part with exactly two nets, or
 * CP_BOARD_NONE. */
typedef struct {
    CpRcPartClass type;
    uint32_t ends[2];
    bool series; /* A resistor of at most 1 kohm. */
    bool high;   /* A gate driver with an output for a high transistor. */
    bool floating; /* The same, and no pin with a name such as "SW" or "OUT". */
    bool drives;   /* It has an output for the gate of a transistor. */
    bool gated;    /* A transistor with a pin "G". */
    bool named;    /* The same, with the names of a source and a drain. */
    bool several;    /* A transistor package with more than one gate or base. */
    unsigned char no_source; /* The transistors without a pin for their source. */
    unsigned char no_drain;  /* The same for the drain. */
} CpRecogPart;

/* The transistors of a package that a pin belongs to, one bit for each. The pin "S1/D2"
 * is the source of one transistor and the drain of another one. All zero: the names
 * do not show it. An emitter is a source, a collector is a drain, and a base is a gate. */
typedef struct {
    unsigned char gate;
    unsigned char source;
    unsigned char drain;
    unsigned char driver; /* The source pin for the driver only. */
    unsigned char anode;   /* The same for the diodes of the package. */
    unsigned char cathode;
} CpRecogRoles;

/* What was examined. A board without parts or nets gives no match, and these
 * numbers show why. */
typedef struct {
    size_t parts;
    size_t parts_unknown;    /* CP_RC_PART_OTHER, with two nets or more. */
    size_t pads;
    size_t pads_no_function; /* Connected IC pads without a pin name. */
    size_t nets;
    size_t unnamed;          /* Obligations without a usable UUID or name. */
} CpRecogExamined;

/* Work space for the objects of one obligation. */
typedef struct {
    CpOblObject objects[CP_OBL_OBJECTS_EACH];
    char names[CP_OBL_OBJECTS_EACH][CP_OBL_NET_CAP];
    size_t count;
    bool unusable;
    bool repeated; /* It has an object two times. */
} CpRecogDraft;

/* An obligation of this run. number is 0 for a free place. */
typedef struct {
    uint64_t key;
    uint64_t other;
    uint32_t number;
    uint32_t match; /* The number of the last match with this obligation. */
} CpRecogSeen;

/* All results of one board: about 30 MB, so keep it in static storage. The part
 * and net tables use the record numbers of the index. */
typedef struct {
    CpRecogMatch matches[CP_RECOG_MAX_MATCHES];
    size_t match_count;
    uint32_t numbers[CP_RECOG_MAX_NUMBERS];
    size_t number_count;
    CpRecogObject objects[CP_RECOG_MAX_OBJECTS];
    size_t object_count;
    size_t late; /* Objects that came after the proof. The rules refuse them, so it is 0. */
    size_t added; /* Obligations that were not in the set before. */
    uint64_t design_hash; /* Of the parts, values, pins and nets. Never 0. */
    CpRecogExamined examined;
    uint64_t steps; /* How often the rules read a pad, a class or a pin name. It shows the
                     * work for a board, and it does not depend on the computer. */
    CpRecogPart parts[CP_RECOG_MAX_PARTS];
    uint32_t only_ground; /* The only ground net with a pad, or CP_BOARD_NONE. */
    unsigned char nets[CP_RECOG_MAX_NETS]; /* CpRcNetClass */
    uint32_t pins[CP_RECOG_MAX_PADS]; /* CP_RC_PIN_ bits */
    CpRecogRoles roles[CP_RECOG_MAX_PADS]; /* Of the pins of transistors. */
    uint32_t capacitors[CP_RECOG_MAX_NETS]; /* Pads of capacitors to ground. */
    uint32_t chips[CP_RECOG_MAX_NETS]; /* The CP_RC_PIN_ bits of the IC pins. */
    uint32_t part_order[CP_RECOG_MAX_PARTS]; /* In the order of the references. */
    uint32_t net_order[CP_RECOG_MAX_NETS];   /* In the order of the names. */
    uint32_t net_first[CP_RECOG_MAX_NETS];   /* In net_pads. */
    uint32_t net_count[CP_RECOG_MAX_NETS];
    uint32_t net_pads[CP_RECOG_MAX_PADS];    /* In the order of the parts. */
    uint32_t work[CP_RECOG_MAX_NETS];
    uint32_t more[CP_RECOG_MAX_NETS];
    uint32_t wide[CP_RECOG_MAX_NETS];
    uint32_t part_table[CP_RECOG_PART_TABLE]; /* By UUID: the part + 1, or 0. */
    uint64_t part_data[CP_RECOG_MAX_PARTS]; /* A hash, or 0 if it is not known. */
    uint64_t net_identity[CP_RECOG_MAX_NETS];
    uint32_t crowded_net;  /* With more pads than the rules examine, or CP_BOARD_NONE. */
    uint32_t crowded_part; /* The same for a part. */
    CpRecogDraft draft;
    CpRecogSeen seen[CP_RECOG_SEEN];
} CpRecognition;

/* Find the circuits of a board and add their obligations to the set. set can
 * be NULL: then the matches have no obligations. The same board gives the same
 * result. A second run with the same set adds nothing, also after a part was
 * moved. On an error the set can have some of the obligations: do not save it.
 *
 * The caller has the round of the set, because a handoff can also give
 * obligations: cp_obl_derive_begin, cp_recognise, the handoff,
 * cp_recog_identify, and then cp_obl_derived with design_hash. That hash and
 * the texts do not change if a part moves. */
bool cp_recognise(CpRecognition *result, const CpBoardIndex *board, CpOblSet *set,
                  CpError *error);

/* The identity of an object of an obligation: a hash of what it is in the
 * design and of its nets. See CpOblObject. All callers use this function, because two methods
 * give two hashes. result must be from cp_recognise for the same board. Return
 * 0 for an object that is not on the board, for two parts with one UUID and for
 * a symbol. */
uint64_t cp_recog_identity(CpRecognition *result, const CpBoardIndex *board,
                           const CpOblObject *object);
/* Give the current identity of the objects of all obligations, also of those
 * that only an agent gave. Call it after all drafts of the round. */
bool cp_recog_identify(CpRecognition *result, const CpBoardIndex *board, CpOblSet *set,
                       CpError *error);

const char *cp_recog_kind_name(CpRecogKind kind);
const char *cp_rc_part_class_name(CpRcPartClass type);

/* Write the matches as one JSON object. Return false on a write failure. */
bool cp_recog_report(const CpRecognition *result, FILE *out);

#endif
