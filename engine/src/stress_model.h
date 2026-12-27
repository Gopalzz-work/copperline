#ifndef COPPERLINE_STRESS_MODEL_H
#define COPPERLINE_STRESS_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_tree.h"
#include "rail_model.h"

/* The stress model states the ambient temperature, the derating policy, the
 * stress and the limits of each part, the resistor networks, the voltages that
 * each pin survives, the protection parts and the faults. It names one rail
 * model. Keep docs/stress-check.md in step. */
enum {
    CP_STRESS_MAX_DECLARATIONS = 256,
    CP_STRESS_MAX_NUMBERS = 1024,
    CP_STRESS_MAX_POINTS = 512,
    CP_STRESS_MAX_NAMES = 2048,
    CP_STRESS_NAME_CAP = CP_CIRCUIT_ID_CAP,
    CP_STRESS_STANDARD_CAP = 96,
    CP_STRESS_MODEL_NONE = -1
};

/* The order is the order of the arrays in the document. */
typedef enum {
    CP_STRESS_DECL_ENVIRONMENT = 0,
    CP_STRESS_DECL_POLICY = 1,
    CP_STRESS_DECL_PART = 2,
    CP_STRESS_DECL_NETWORK = 3,
    CP_STRESS_DECL_WITHSTAND = 4,
    CP_STRESS_DECL_PROTECTION = 5,
    CP_STRESS_DECL_FAULT = 6,
    CP_STRESS_DECL_EXCLUSION = 7,
    CP_STRESS_DECL_COUNT = 8
} CpStressDeclKind;

typedef enum {
    CP_STRESS_VOLTAGE = 0,
    CP_STRESS_CURRENT = 1,
    CP_STRESS_POWER = 2,
    CP_STRESS_TEMPERATURE = 3,
    CP_STRESS_QUANTITY_COUNT = 4
} CpStressQuantityKind;

/* The first three groups have one item for each quantity, in its order. */
typedef enum {
    CP_STRESS_SLOT_APPLIED = 0,
    CP_STRESS_SLOT_APPLIED_CURRENT = 1,
    CP_STRESS_SLOT_APPLIED_POWER = 2,
    CP_STRESS_SLOT_LIMIT = 3,
    CP_STRESS_SLOT_LIMIT_CURRENT = 4,
    CP_STRESS_SLOT_LIMIT_POWER = 5,
    CP_STRESS_SLOT_LIMIT_TEMPERATURE = 6,
    CP_STRESS_SLOT_CURVE = 7,
    CP_STRESS_SLOT_CURVE_CURRENT = 8,
    CP_STRESS_SLOT_CURVE_POWER = 9,
    CP_STRESS_SLOT_THERMAL = 10,    /* A thermal resistance to the ambient. */
    CP_STRESS_SLOT_AMBIENT = 11,
    CP_STRESS_SLOT_REFERENCE = 12,  /* The reference voltage of a network. */
    CP_STRESS_SLOT_OUTPUT = 13,     /* The permitted output of a network. */
    CP_STRESS_SLOT_SURVIVES = 14,   /* The voltages that a pin survives. */
    CP_STRESS_SLOT_ESD_RATING = 15,
    CP_STRESS_SLOT_CLAMP = 16,
    CP_STRESS_SLOT_PULSE = 17,
    CP_STRESS_SLOT_BLOCKS = 18,
    CP_STRESS_SLOT_LET_THROUGH = 19,
    CP_STRESS_SLOT_FAULT_CURRENT = 20,
    CP_STRESS_SLOT_PATH_CURRENT = 21,
    CP_STRESS_SLOT_LEVEL = 22,
    CP_STRESS_SLOT_IMPEDANCE = 23,
    CP_STRESS_SLOT_COUNT = 24
} CpStressSlot;

typedef enum {
    CP_STRESS_NETWORK_FEEDBACK = 1,
    CP_STRESS_NETWORK_DIVIDER = 2
} CpStressNetworkKind;

typedef enum {
    CP_STRESS_CLAMP = 1,
    CP_STRESS_BARRIER = 2,
    CP_STRESS_CURRENT_LIMIT = 3
} CpStressProtectionKind;

typedef enum {
    CP_STRESS_OPEN = 1,
    CP_STRESS_SHORT = 2,
    CP_STRESS_REVERSE = 3,
    CP_STRESS_SURGE = 4,
    CP_STRESS_ESD = 5,
    CP_STRESS_FAULT_KINDS = 5
} CpStressFaultKind;

/* The choice of an exclusion for a net or a pin, after the kinds of faults. */
enum {
    CP_STRESS_EXCLUDED_NET = CP_STRESS_FAULT_KINDS + 1,
    CP_STRESS_EXCLUDED_PIN = CP_STRESS_FAULT_KINDS + 2
};

/* How the engine finds the value of a quantity. */
typedef enum {
    CP_STRESS_FROM_NOTHING = 0,
    CP_STRESS_FROM_NUMBER = 1,   /* The model states the value. */
    CP_STRESS_FROM_PINS = 2,     /* The voltage between two pins. */
    CP_STRESS_FROM_SOURCE = 3,   /* The current or the loss of a source. */
    CP_STRESS_FROM_VOLTAGE = 4,  /* V * V / R */
    CP_STRESS_FROM_CURRENT = 5,  /* I * I * R */
    CP_STRESS_FROM_PRODUCT = 6   /* V * I */
} CpStressMethod;

typedef enum {
    CP_STRESS_LIST_NONE = 0,
    CP_STRESS_LIST_RECOMMENDED = 1,
    CP_STRESS_LIST_ABSOLUTE = 2
} CpStressList;

/* One number with its evidence, or one curve with its points. The values are
 * canonical. absolute is true when only the absolute maximum list of the part
 * record supports the number. */
typedef struct {
    CpStressSlot slot;
    unsigned cases;
    bool has_low;
    bool has_high;
    int64_t low;
    int64_t high;
    CpRailSpan points;
    CpStressList list;
    char rating[CP_PART_NAME_CAP];
    char rating_conditions[CP_PART_TEXT_CAP];
    CpRailRating rating_state;
    bool absolute;
    char conditions[CP_PART_TEXT_CAP];
    char evidence[CP_PART_TEXT_CAP];
} CpStressNumber;

typedef struct {
    int64_t temperature;
    int64_t limit;
} CpStressPoint;

typedef struct {
    bool stated;
    bool excluded;
    CpStressMethod method;
    CpRailSlot mode; /* The load mode of a source. */
    char reason[CP_PART_TEXT_CAP];
    char pins[2][CP_CIRCUIT_PIN_TEXT_CAP];
    char source[CP_RAIL_NAME_CAP];
    char policy[CP_STRESS_NAME_CAP];
} CpStressQuantity;

/* tolerance, aging and drift are ratios of the value. drift is for 1 K. */
typedef struct {
    bool stated;
    int64_t value;
    int64_t tolerance;
    int64_t aging;
    int64_t drift;
    int64_t reference; /* The temperature of the value. */
    char evidence[CP_PART_TEXT_CAP];
} CpStressResistor;

/* One declaration. The kind says which members it uses:
 *   policy: choice is the quantity, factor or margin the reduction
 *   part: quantities, resistor
 *   network: components has the top and the bottom resistor, and then the
 *            parts on the tap that take no steady current
 *   withstand: pins, reason (why the voltage does not stress the part)
 *   protection: choice is the kind, faults the kinds of faults
 *   fault: choice is the kind, components has one item
 *   exclusion: choice is a kind of fault, or 0 for the derating.
 *     CP_STRESS_EXCLUDED_NET has no component, and its id is the net.
 *     CP_STRESS_EXCLUDED_PIN has one item in pins
 * The join of the sources sets the members after hash. */
typedef struct {
    CpStressDeclKind kind;
    char id[CP_STRESS_NAME_CAP];
    unsigned choice;
    CpRailSpan components;
    CpRailSpan pins;
    CpRailSpan numbers;
    unsigned faults;
    int64_t factor;
    int64_t margin;
    CpStressQuantity quantities[CP_STRESS_QUANTITY_COUNT];
    CpStressResistor resistor;
    char standard[CP_STRESS_STANDARD_CAP];
    char reason[CP_PART_TEXT_CAP];
    char evidence[CP_PART_TEXT_CAP];
    char reviewer[CP_PART_ID_CAP];
    char date[CP_PART_DATE_CAP];
    char stated_digest[32];
    uint64_t hash;
    char digest[32];
    CpRailReview review;
    bool record_incomplete;
    bool number_conflict;
} CpStressDeclaration;

typedef struct {
    char rails[CP_PLAN_FILE_CAP];
    CpStressDeclaration items[CP_STRESS_MAX_DECLARATIONS];
    size_t count;
    CpStressNumber numbers[CP_STRESS_MAX_NUMBERS];
    size_t number_count;
    CpStressPoint points[CP_STRESS_MAX_POINTS];
    size_t point_count;
    char names[CP_STRESS_MAX_NAMES][CP_STRESS_NAME_CAP];
    size_t name_count;
} CpStressModel;

/* reason and path are as in CpPlanError. */
bool cp_stress_model_load(const char *text, size_t len, CpJsonTree *tree,
                          CpStressModel *model, CpPlanError *error);
const char *cp_stress_slot_name(CpStressSlot slot);
CpDimension cp_stress_slot_dimension(CpStressSlot slot);
const char *cp_stress_kind_name(CpStressDeclKind kind);
const char *cp_stress_quantity_name(CpStressQuantityKind quantity);
const char *cp_stress_fault_name(unsigned kind);
/* The word of the choice of a declaration, or an empty text. */
const char *cp_stress_choice_name(const CpStressDeclaration *d);
const char *cp_stress_name(const CpStressModel *model, const CpRailSpan *span,
                           size_t index);
/* Return the declaration index, or CP_STRESS_MODEL_NONE. */
int cp_stress_find(const CpStressModel *model, CpStressDeclKind kind,
                   const char *id);

#endif
