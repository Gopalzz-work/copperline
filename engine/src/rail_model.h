#ifndef COPPERLINE_RAIL_MODEL_H
#define COPPERLINE_RAIL_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "circuit.h"
#include "json_tree.h"
#include "part_record.h"
#include "requirements.h"
#include "schem_plan.h"

/* The rail model states what the circuit, the requirements and the part
 * records cannot state: sources, loads, logic levels, connector roles and
 * sequences. Keep docs/rail-check.md in step. */
enum {
    CP_RAIL_MAX_DECLARATIONS = 320,
    CP_RAIL_MAX_STATEMENTS = 1536,
    CP_RAIL_MAX_NAMES = 2048,
    CP_RAIL_MAX_CONTACTS = 512,
    CP_RAIL_MAX_RAILS = 32,
    CP_RAIL_MAX_RETURNS = 8,
    CP_RAIL_NAME_CAP = CP_CIRCUIT_NAME_CAP,
    CP_RAIL_MODEL_NONE = -1
};

/* The order is the order of the arrays in the document. */
typedef enum {
    CP_RAIL_DECL_RAIL = 0,
    CP_RAIL_DECL_RETURN = 1,
    CP_RAIL_DECL_SOURCE = 2,
    CP_RAIL_DECL_LOAD = 3,
    CP_RAIL_DECL_INTERFACE = 4,
    CP_RAIL_DECL_PORT = 5,
    CP_RAIL_DECL_CONNECTOR = 6,
    CP_RAIL_DECL_SEQUENCE = 7,
    CP_RAIL_DECL_EXCLUSION = 8,
    CP_RAIL_DECL_COUNT = 9
} CpRailDeclKind;

typedef enum {
    CP_RAIL_CONTINUOUS = 0,
    CP_RAIL_STARTUP = 1,
    CP_RAIL_PEAK = 2,
    CP_RAIL_SUPPLY = 3,
    CP_RAIL_VOLTAGE = 4,
    CP_RAIL_DROP = 5,
    CP_RAIL_DROPOUT = 6,
    CP_RAIL_EFFICIENCY = 7,
    CP_RAIL_QUIESCENT = 8,
    CP_RAIL_VOH = 9,
    CP_RAIL_VOL = 10,
    CP_RAIL_VIH = 11,
    CP_RAIL_VIL = 12,
    CP_RAIL_INPUT_MAX = 13,
    CP_RAIL_UNPOWERED_MAX = 14,
    CP_RAIL_READY = 15,
    CP_RAIL_DELAY = 16,
    CP_RAIL_SLOT_COUNT = 17
} CpRailSlot;

enum { CP_RAIL_MODE_COUNT = 3 };

typedef enum {
    CP_RAIL_PEAKS_ALL = 1,
    CP_RAIL_PEAKS_ONE = 2
} CpRailPeakRule;

typedef enum {
    CP_RAIL_EXTERNAL = 1,
    CP_RAIL_LINEAR = 2,
    CP_RAIL_SWITCHING = 3,
    CP_RAIL_SWITCH = 4,
    CP_RAIL_PASS = 5
} CpRailSourceKind;

typedef enum {
    CP_RAIL_INPUT = 1,
    CP_RAIL_OUTPUT = 2,
    CP_RAIL_OPEN_DRAIN = 3,
    CP_RAIL_TRI_STATE = 4,
    CP_RAIL_BIDIRECTIONAL = 5,
    CP_RAIL_PULL_UP = 6,
    CP_RAIL_OPEN_DRAIN_IO = 7
} CpRailRole;

typedef enum {
    CP_RAIL_CONTACT_POWER_IN = 1,
    CP_RAIL_CONTACT_POWER_OUT = 2,
    CP_RAIL_CONTACT_RETURN = 3,
    CP_RAIL_CONTACT_SIGNAL_IN = 4,
    CP_RAIL_CONTACT_SIGNAL_OUT = 5,
    CP_RAIL_CONTACT_BIDIRECTIONAL = 6,
    CP_RAIL_CONTACT_OPEN = 7
} CpRailContactRole;

typedef enum {
    CP_RAIL_REVIEW_MISSING = 0,
    CP_RAIL_REVIEW_STALE = 1,
    CP_RAIL_REVIEW_CURRENT = 2
} CpRailReview;

typedef struct {
    size_t start;
    size_t count;
} CpRailSpan;

/* What the part record says about the rating that a statement names. */
typedef enum {
    CP_RAIL_RATING_NONE = 0,
    CP_RAIL_RATING_OK = 1,
    CP_RAIL_RATING_MISSING = 2,
    CP_RAIL_RATING_ABSOLUTE = 3,
    CP_RAIL_RATING_CONFLICT = 4
} CpRailRating;

/* One number with its evidence. low and high are canonical values. cases is a
 * mask of operating points. With scaled, the value is of_supply (10^-6) times
 * the supply voltage, plus low or high. rating and rating_conditions name a
 * recommended rating of the part record. */
typedef struct {
    CpRailSlot slot;
    unsigned cases;
    bool has_low;
    bool has_high;
    int64_t low;
    int64_t high;
    bool scaled;
    int64_t of_supply;
    char rating[CP_PART_NAME_CAP];
    char rating_conditions[CP_PART_TEXT_CAP];
    CpRailRating rating_state;
    char conditions[CP_PART_TEXT_CAP];
    char evidence[CP_PART_TEXT_CAP];
} CpRailStatement;

typedef struct {
    char pin[CP_CIRCUIT_PIN_TEXT_CAP];
    char net[CP_RAIL_NAME_CAP];
    CpRailContactRole role;
    char mate_pin[CP_CIRCUIT_PIN_TEXT_CAP];
    CpRailContactRole mate_role;
} CpRailContact;

/* One declaration. The kind says which members it uses:
 *   rail: id is the net, other the return net, choice the peak rule
 *   return: id is the net, nets the joined nets
 *   source: components has one item, choice is the kind
 *   port: other is the supply pin, choice the role
 *   interface: id is the net, reason the exclusive drive
 *   connector: id is the component, other the mating part
 *   sequence: net is the first rail, other the second rail
 *   exclusion: net, other (a requirement) or after (a check), reason
 * The join of the sources sets the members after hash. */
typedef struct {
    CpRailDeclKind kind;
    char id[CP_RAIL_NAME_CAP];
    char net[CP_RAIL_NAME_CAP];
    char other[CP_RAIL_NAME_CAP];
    char after[CP_RAIL_NAME_CAP];
    char reason[CP_PART_TEXT_CAP];
    char evidence[CP_PART_TEXT_CAP];
    unsigned choice;
    CpRailSpan components;
    CpRailSpan pins;
    CpRailSpan inputs;
    CpRailSpan nets;
    CpRailSpan requirements;
    CpRailSpan contacts;
    CpRailSpan statements;
    char reviewer[CP_PART_ID_CAP];
    char date[CP_PART_DATE_CAP];
    char stated_digest[32];
    uint64_t hash;
    char digest[32];
    CpRailReview review;
    bool record_incomplete;
    bool number_conflict;
    bool pin_conflict;
    bool open_pin;
    bool split;
    bool absolute_voltage;
} CpRailDeclaration;

typedef struct {
    char plan[CP_PLAN_FILE_CAP];
    char requirements[CP_PLAN_FILE_CAP];
    unsigned cases;
    CpRailDeclaration items[CP_RAIL_MAX_DECLARATIONS];
    size_t count;
    CpRailStatement statements[CP_RAIL_MAX_STATEMENTS];
    size_t statement_count;
    char names[CP_RAIL_MAX_NAMES][CP_RAIL_NAME_CAP];
    size_t name_count;
    CpRailContact contacts[CP_RAIL_MAX_CONTACTS];
    size_t contact_count;
} CpRailModel;

/* reason and path are as in CpPlanError. */
bool cp_rail_model_load(const char *text, size_t len, CpJsonTree *tree,
                        CpRailModel *model, CpPlanError *error);
const char *cp_rail_slot_name(CpRailSlot slot);
CpDimension cp_rail_slot_dimension(CpRailSlot slot);
/* The singular name, for example rail or load. */
const char *cp_rail_kind_name(CpRailDeclKind kind);
/* The word of the choice of a declaration, or an empty text. */
const char *cp_rail_choice_name(CpRailDeclKind kind, unsigned choice);
const char *cp_rail_contact_name(CpRailContactRole role);
/* Return the declaration index, or CP_RAIL_MODEL_NONE. */
int cp_rail_find(const CpRailModel *model, CpRailDeclKind kind, const char *id);

#endif
