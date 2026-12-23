#ifndef COPPERLINE_PCB_MODEL_H
#define COPPERLINE_PCB_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "circuit.h"
#include "json_tree.h"
#include "part_record.h"
#include "rail_model.h"
#include "requirements.h"
#include "schem_plan.h"

/* The constraint model states the electrical side: net classes, budgets,
 * methods, distances and obligations. The process profile states the
 * fabrication side: copper, limits and price preferences. The two never mix.
 * Lengths are in nanometres, temperatures in 10^-6 degC, and currents and
 * voltages in the canonical unit of cp_quantity_canonical. Keep
 * docs/pcb-constraints.md in step. */
enum {
    CP_PCB_MAX_ITEMS = 256,
    CP_PCB_MAX_CLASSES = 16,
    CP_PCB_MAX_METHODS = 8,
    CP_PCB_MAX_TABLES = 8,
    CP_PCB_MAX_ROWS = 128,
    CP_PCB_MAX_OBLIGATIONS = 128,
    CP_PCB_MAX_NETS = 2048,
    CP_PCB_MAX_PINS = 1024,
    CP_PCB_LAYER_COUNT = 2,
    CP_PCB_NAME_CAP = 32,
    CP_PCB_MAX_LENGTH = 1000000000, /* 1 m */
    CP_PCB_NONE = -1
};

typedef enum {
    CP_PCB_ITEM_ENVIRONMENT = 0,
    CP_PCB_ITEM_CLASS = 1,
    CP_PCB_ITEM_METHOD = 2,
    CP_PCB_ITEM_TABLE = 3,
    CP_PCB_ITEM_OBLIGATION = 4,
    CP_PCB_ITEM_COPPER = 5,
    CP_PCB_ITEM_LAYER = 6,
    CP_PCB_ITEM_LIMIT = 7,
    CP_PCB_ITEM_PREFERENCE = 8,
    CP_PCB_ITEM_COUNT = 9
} CpPcbItemKind;

/* One reviewed declaration. The digest covers all members except review. */
typedef struct {
    CpPcbItemKind kind;
    char id[CP_PCB_NAME_CAP];
    char evidence[CP_PART_TEXT_CAP];
    char reviewer[CP_PART_ID_CAP];
    char date[CP_PART_DATE_CAP];
    char stated_digest[32];
    uint64_t hash;
    char digest[32];
    CpRailReview review;
} CpPcbItem;

typedef enum {
    CP_PCB_LENGTH = 0,
    CP_PCB_VOLTAGE = 1,
    CP_PCB_CURRENT = 2,
    CP_PCB_TEMPERATURE = 3, /* degC, a level */
    CP_PCB_RISE = 4,        /* K, a difference */
    CP_PCB_COUNT = 5        /* A number without a unit. */
} CpPcbQuantity;

/* A number with its evidence. absent is the reason why it does not apply. */
typedef struct {
    bool stated;
    bool has_low;
    bool has_high;
    int64_t low;
    int64_t high;
    char evidence[CP_PART_TEXT_CAP];
    char absent[CP_PART_TEXT_CAP];
} CpPcbNumber;

typedef struct {
    size_t item;
    char condition[CP_PART_TEXT_CAP];
    CpPcbNumber ambient;
    char clearance[CP_PCB_NAME_CAP];
    char creepage[CP_PCB_NAME_CAP];
    char no_creepage[CP_PART_TEXT_CAP];
} CpPcbEnvironment;

/* preferred is the default of the router. It is never a limit. */
typedef struct {
    bool has_preferred;
    bool has_max;
    int64_t preferred;
    int64_t max;
} CpPcbBounds;

/* reference is the return that the voltage of the signals is relative to. */
typedef struct {
    size_t item;
    char role[CP_PCB_NAME_CAP];
    char reference[CP_CIRCUIT_NAME_CAP];
    CpRailSpan nets;
    bool layers[CP_PCB_LAYER_COUNT];
    CpPcbNumber current;
    CpPcbNumber voltage;
    CpPcbNumber rise;
    CpPcbNumber length;
    CpPcbNumber drop;
    CpPcbBounds width;
    CpPcbBounds clearance;
} CpPcbClass;

/* current = factor * rise^rise_exponent * area^area_exponent, with the current
 * in ampere, the rise in kelvin and the area in area_unit (square nanometres).
 * The factors have 10^6 units. */
typedef struct {
    size_t item;
    int layer;
    int64_t factor;
    int64_t rise_exponent;
    int64_t area_exponent;
    int64_t area_unit;
    int64_t current_max;
    int64_t rise_min;
    int64_t rise_max;
    int64_t width_max;
} CpPcbMethod;

typedef struct {
    int64_t up_to;
    int64_t distance;
} CpPcbRow;

typedef enum {
    CP_PCB_TABLE_CLEARANCE = 1,
    CP_PCB_TABLE_CREEPAGE = 2
} CpPcbTableKind;

typedef struct {
    size_t item;
    CpPcbTableKind kind;
    char condition[CP_PART_TEXT_CAP];
    CpRailSpan rows;
} CpPcbTable;

typedef enum {
    CP_PCB_PLACEMENT = 1,
    CP_PCB_FEEDBACK = 2,
    CP_PCB_RETURN_PATH = 3,
    CP_PCB_PAIR = 4,
    CP_PCB_VIA = 5,
    CP_PCB_TEST_ACCESS = 6
} CpPcbObligationKind;

typedef enum {
    CP_PCB_CHECKER = 1,
    CP_PCB_REVIEW = 2,
    CP_PCB_BENCH = 3
} CpPcbMeans;

/* The largest value of one quantity. Only the last three have a KiCad rule. */
typedef enum {
    CP_PCB_MAX_DISTANCE = 0,
    CP_PCB_MAX_TRACK = 1,
    CP_PCB_MAX_SKEW = 2,
    CP_PCB_MAX_VIAS = 3,
    CP_PCB_LIMIT_KINDS = 4
} CpPcbObligationLimit;

typedef struct {
    char component[CP_CIRCUIT_ID_CAP];
    char pin[CP_CIRCUIT_PIN_TEXT_CAP];
} CpPcbPin;

/* nets are the subject. away names the nets to stay away from, and reference
 * is the return net. cases is a mask of operating cases, and 0 means all. */
typedef struct {
    size_t item;
    CpPcbObligationKind kind;
    unsigned cases;
    char statement[CP_PART_TEXT_CAP];
    CpRailSpan pins;
    CpRailSpan nets;
    CpRailSpan away;
    char reference[CP_CIRCUIT_NAME_CAP];
    char requirement[CP_REQ_ID_CAP];
    CpPcbMeans means;
    char verifier[CP_PART_TEXT_CAP];
    CpPcbNumber limits[CP_PCB_LIMIT_KINDS];
} CpPcbObligation;

/* Resistivity in 10^-15 ohm metre at reference, and its rise in 10^-6 for each
 * kelvin. */
typedef struct {
    size_t item;
    int64_t resistivity;
    int64_t coefficient;
    int64_t reference;
} CpPcbCopper;

typedef struct {
    size_t item;
    bool stated;
    int64_t thickness; /* The least finished thickness. */
} CpPcbLayer;

typedef enum {
    CP_PCB_LIMIT_TRACK_WIDTH = 0,
    CP_PCB_LIMIT_CLEARANCE = 1,
    CP_PCB_LIMIT_HOLE_SIZE = 2,
    CP_PCB_LIMIT_VIA_DIAMETER = 3,
    CP_PCB_LIMIT_ANNULAR_WIDTH = 4,
    CP_PCB_LIMIT_HOLE_TO_HOLE = 5,
    CP_PCB_LIMIT_HOLE_CLEARANCE = 6,
    CP_PCB_LIMIT_EDGE_CLEARANCE = 7,
    CP_PCB_LIMIT_COUNT = 8
} CpPcbLimitKind;

typedef struct {
    size_t item;
    bool stated;
    bool has_max;
    int64_t min;
    int64_t max;
} CpPcbLimit;

typedef struct {
    size_t item;
    bool stated;
    int64_t value;
} CpPcbPreference;

typedef struct {
    char rails[CP_PLAN_FILE_CAP];
    char profile[CP_PLAN_FILE_CAP];
    char process[CP_PART_NAME_CAP];
    char revision[CP_PART_NAME_CAP];
    CpPcbItem items[CP_PCB_MAX_ITEMS];
    size_t item_count;
    CpPcbEnvironment environment;
    CpPcbClass classes[CP_PCB_MAX_CLASSES];
    size_t class_count;
    CpPcbMethod methods[CP_PCB_MAX_METHODS];
    size_t method_count;
    CpPcbTable tables[CP_PCB_MAX_TABLES];
    size_t table_count;
    CpPcbRow rows[CP_PCB_MAX_ROWS];
    size_t row_count;
    CpPcbObligation obligations[CP_PCB_MAX_OBLIGATIONS];
    size_t obligation_count;
    char nets[CP_PCB_MAX_NETS][CP_CIRCUIT_NAME_CAP];
    size_t net_count;
    CpPcbPin pins[CP_PCB_MAX_PINS];
    size_t pin_count;
    CpPcbCopper copper;
    CpPcbLayer layers[CP_PCB_LAYER_COUNT];
    CpPcbLimit limits[CP_PCB_LIMIT_COUNT];
    CpPcbPreference preferences[CP_PCB_LIMIT_COUNT];
} CpPcbModel;

/* Load the constraint model. It clears the model first. */
bool cp_pcb_model_load(const char *text, size_t len, CpJsonTree *tree,
                       CpPcbModel *model, CpPlanError *error);
/* Add the process profile to the model. */
bool cp_pcb_profile_load(const char *text, size_t len, CpJsonTree *tree,
                         CpPcbModel *model, CpPlanError *error);

const char *cp_pcb_item_name(CpPcbItemKind kind);
const char *cp_pcb_layer_name(size_t layer);
const char *cp_pcb_limit_name(CpPcbLimitKind kind);
const char *cp_pcb_obligation_name(CpPcbObligationKind kind);
const char *cp_pcb_means_name(CpPcbMeans means);
const char *cp_pcb_quantity_name(CpPcbObligationLimit limit);

#endif
