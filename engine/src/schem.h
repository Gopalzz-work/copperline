#ifndef COPPERLINE_SCHEM_H
#define COPPERLINE_SCHEM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "circuit.h"
#include "kicad_library.h"
#include "part_binding.h"
#include "part_record.h"
#include "schem_plan.h"
#include "schem_text.h"
#include "status.h"

/* The design that the schematic writer uses: the connectivity graph, the
 * resolved parts and the sheets. It has no coordinates. Lengths are in
 * nanometres. Keep docs/schematic-generation.md in step. */
enum {
    CP_SCHEM_MAX_SHEETS = CP_CIRCUIT_MAX_GROUPS + 1,
    CP_SCHEM_MAX_SYMBOL_PINS = 16384,
    CP_SCHEM_MAX_RECORD_PINS = 4096,
    CP_SCHEM_MAX_PADS = 8192,
    CP_SCHEM_MAX_LOCAL_NETS = 4096,
    CP_SCHEM_DEFINITION_CAP = 8388608,
    CP_SCHEM_ID_CAP = 256,
    CP_SCHEM_SUBJECT_CAP = 640,
    CP_SCHEM_FILE_CAP = 80,
    CP_SCHEM_NONE = -1
};

/* The first refusal. subject names the object of the input. */
typedef struct {
    CpError error;
    char subject[CP_SCHEM_SUBJECT_CAP];
} CpSchemError;

typedef struct {
    char number[CP_PART_NUMBER_CAP];
    char function[CP_PART_NAME_CAP];
    CpPinType type;
    CpPolarity polarity;
    unsigned unit;
    bool exposed_pad;
    bool no_connect;
} CpSchemRecordPin;

/* One footprint pad and the index of its pin in record_pins. */
typedef struct {
    char number[CP_PART_NUMBER_CAP];
    size_t record;
} CpSchemPad;

/* One connection point of a symbol. y points up, as in a library. record is an
 * index into record_pins. The identity is the number as the definition writes
 * it, for example [3,9] for two stacked pins, with an offset from the start of
 * the embedded definition. */
typedef struct {
    char number[CP_PART_NUMBER_CAP];
    char name[CP_PART_NAME_CAP];
    CpPinType type;
    unsigned unit;
    unsigned angle;
    bool hidden;
    bool alternates;
    int64_t x;
    int64_t y;
    size_t record;
    size_t identity_start;
    size_t identity_length;
} CpSchemSymbolPin;

typedef struct {
    int64_t left;
    int64_t top;
    int64_t right;
    int64_t bottom;
} CpSchemBox;

typedef enum {
    CP_ORIGIN_NONE = 0,
    CP_ORIGIN_STOCK = 1,
    CP_ORIGIN_GENERATED = 2,
    CP_ORIGIN_KEPT = 3
} CpSchemOrigin;

/* A definition in the store of the design. */
typedef struct {
    size_t start;
    size_t length;
} CpSchemSpan;

/* One resolved part. embedded is the definition for lib_symbols. local is the
 * definition for the project library, and it is empty for a stock symbol.
 * definition_hash identifies the symbol that the sheet uses: the stock
 * definition or the local definition. generated_hash is the hash of the last
 * definition that Copperline generated, so that a hand edit is visible. common
 * is true when the record has a pin that all units share. */
typedef struct {
    char id[CP_PART_NAME_CAP];
    char manufacturer[CP_PART_ID_CAP];
    char orderable_id[CP_PART_ID_CAP];
    char footprint[CP_FOOTPRINT_CAP];
    char package[CP_PART_NAME_CAP];
    char source_title[CP_PART_TEXT_CAP];
    char source_locator[CP_PART_TEXT_CAP];
    char source_revision[CP_PART_NAME_CAP];
    char source_sha256[CP_PART_HASH_CAP];
    char pin_evidence[CP_PART_TEXT_CAP];
    char record_hash[32];
    char content_hash[32];
    CpSchemOrigin origin;
    bool hand_edited;
    char symbol_name[CP_LIB_ID_CAP];
    char library_id[CP_SCHEM_ID_CAP];
    char library_hash[32];
    char definition_hash[32];
    char generated_hash[32];
    char outcome[24];
    char reason[40];
    char miss_basis[24];
    char reviewer[CP_PART_ID_CAP];
    char review_date[CP_PART_DATE_CAP];
    char review_reason[CP_PART_TEXT_CAP];
    char binding_digest[32];
    CpSchemSpan embedded;
    CpSchemSpan local;
    /* The definition behind generated_hash, or empty if it is not known. */
    CpSchemSpan generated;
    CpKlibUse use;
    unsigned unit_count;
    bool common;
    size_t record_pin_start;
    size_t record_pin_count;
    size_t pad_start;
    size_t pad_count;
    size_t symbol_pin_start;
    size_t symbol_pin_count;
    CpSchemBox box;
    /* The graphics of each unit without the pins. Unit 0 is common to all
     * units. right is below left for a unit without graphics. */
    CpSchemBox bodies[CP_CIRCUIT_MAX_UNITS + 1];
} CpSchemPart;

/* A local symbol of an earlier revision that no part of the plan uses. It stays
 * in the project library after an explicit decision. */
typedef struct {
    char id[CP_PART_NAME_CAP];
    char manufacturer[CP_PART_ID_CAP];
    char orderable_id[CP_PART_ID_CAP];
    char library_id[CP_SCHEM_ID_CAP];
    char content_hash[32];
    char definition_hash[32];
    char generated_hash[32];
    char miss_basis[24];
    bool hand_edited;
    CpSchemSpan local;
    CpSchemSpan generated;
} CpSchemKeptSymbol;

/* Where the value of a component comes from. */
typedef enum {
    CP_VALUE_PLAN = 0,
    CP_VALUE_CIRCUIT = 1,
    CP_VALUE_PART = 2
} CpValueSource;

/* The result for one statement of the circuit. The index is that of the
 * statements of the graph. override is an index of the plan. AMOUNT_ONLY means
 * that the amounts are equal and that only one side has more text: rest is its
 * place in the value or in the statement. */
typedef enum {
    CP_STATEMENT_NOT_COMPARED = 0,
    CP_STATEMENT_EQUAL = 1,
    CP_STATEMENT_USED = 2,
    CP_STATEMENT_OVERRIDDEN = 3,
    CP_STATEMENT_AMOUNT_ONLY = 4
} CpStatementResult;

typedef struct {
    CpStatementResult result;
    size_t override;
    size_t rest;
    bool rest_in_value;
} CpSchemStatement;

/* The index is the component index of the graph. */
typedef struct {
    size_t part;
    size_t sheet;
    size_t instance;
    char reference[CP_NAME_CAP];
    char value[CP_NAME_CAP];
    CpValueSource value_source;
    bool fitted;
    /* The functional group of the plan, or CP_SCHEM_NONE. */
    int group;
} CpSchemComponent;

/* One use of a sheet file in the hierarchy. net_of gives the net of this
 * instance for each net of the first instance of the same file. */
typedef struct {
    char path[CP_CIRCUIT_INSTANCE_CAP];
    int parent;
    size_t sheet;
    char uuid[CP_UUID_CAP];
    short net_of[CP_CIRCUIT_MAX_NETS];
    unsigned short pins_inside[CP_CIRCUIT_MAX_NETS];
} CpSchemInstance;

/* A net in one sheet file. net is the graph net of the first instance. */
typedef struct {
    size_t net;
    char name[CP_NAME_CAP];
    bool port;
    bool power_flag;
} CpSchemLocalNet;

/* The state of the pin index of a sheet. NOT_APPLICABLE is a sheet without a
 * part that has a table, or a style without this index. */
typedef enum {
    CP_INDEX_NOT_APPLICABLE = 0,
    CP_INDEX_ON_SHEET = 1,
    CP_INDEX_OMITTED = 2
} CpPinIndex;

/* One sheet file. first is its first instance: the file has the components and
 * nets of that instance. */
typedef struct {
    char file[CP_SCHEM_FILE_CAP];
    char title[CP_NAME_CAP];
    size_t first;
    size_t instance_count;
    int plan;
    size_t net_start;
    size_t net_count;
    /* The style, and the paper that the plan permits or an empty text. */
    CpLayoutStyle style;
    char paper[4];
    size_t group_start;
    size_t group_count;
    size_t note_start;
    size_t note_count;
    /* The result of the layout. */
    CpPinIndex pin_index;
} CpSchemSheet;

/* A functional group. first is the first component that the plan lists, and it
 * gives the heading its identifier. */
typedef struct {
    char heading[CP_NAME_CAP];
    size_t first;
} CpSchemGroup;

/* The statements of the plan for the overviews. controller is a component or
 * CP_SCHEM_NONE. The index of a block is an instance. An empty role and the
 * order 0 mean that the plan does not state them. */
typedef struct {
    char role[CP_PLAN_ROLE_CAP];
    unsigned order;
} CpSchemBlock;

typedef struct {
    int controller;
    CpSchemBlock blocks[CP_SCHEM_MAX_SHEETS];
} CpSchemOverview;

typedef struct {
    char project[CP_STEM_CAP];
    /* The revision for the title blocks, or an empty text. */
    char revision[CP_PLAN_REVISION_CAP];
    CpCircuitGraph graph;
    /* The item after the last part is the symbol of the power flags. */
    CpSchemPart parts[CP_PLAN_MAX_PARTS + 1];
    size_t part_count;
    CpSchemKeptSymbol kept[CP_PLAN_MAX_PARTS];
    size_t kept_count;
    CpSchemRecordPin record_pins[CP_SCHEM_MAX_RECORD_PINS];
    size_t record_pin_count;
    CpSchemPad pads[CP_SCHEM_MAX_PADS];
    size_t pad_count;
    CpSchemSymbolPin symbol_pins[CP_SCHEM_MAX_SYMBOL_PINS];
    size_t symbol_pin_count;
    CpSchemComponent components[CP_CIRCUIT_MAX_COMPONENTS];
    CpSchemStatement statements[CP_CIRCUIT_MAX_STATEMENTS];
    bool no_connect[CP_CIRCUIT_MAX_PINS];
    CpSchemInstance instances[CP_SCHEM_MAX_SHEETS];
    size_t instance_count;
    CpSchemSheet sheets[CP_SCHEM_MAX_SHEETS];
    size_t sheet_count;
    CpSchemLocalNet nets[CP_SCHEM_MAX_LOCAL_NETS];
    size_t net_count;
    CpSchemGroup groups[CP_PLAN_MAX_GROUPS];
    size_t group_count;
    CpSchemOverview overview;
    CpPlanNote notes[CP_PLAN_MAX_NOTES];
    size_t note_count;
    char definitions[CP_SCHEM_DEFINITION_CAP];
    size_t definition_used;
} CpSchematic;

/* Record one refusal and return false. */
bool cp_schem_refuse(CpSchemError *error, const char *reason,
                     const char *subject, const char *message);
bool cp_schem_limit(CpSchemError *error, const char *subject);

/* Join the graph, the plan and the resolved parts. The graph and the parts are
 * already in the design. */
bool cp_schem_model_build(CpSchematic *design, const CpSchemPlan *plan,
                          CpSchemError *error);
/* Give the sheets the styles, the groups and the notes of the plan.
 * cp_schem_model_build calls this after the sheets have their names. */
bool cp_schem_join_layouts(CpSchematic *design, const CpSchemPlan *plan,
                           CpSchemError *error);
/* Give the child sheets the roles and the order of the plan. */
bool cp_schem_join_overview(CpSchematic *design, const CpSchemPlan *plan,
                            CpSchemError *error);
/* The local net of a graph net in this sheet, or CP_SCHEM_NONE. */
int cp_schem_local_net(const CpSchematic *design, const CpSchemSheet *sheet,
                       size_t net);
/* The graph pin of a component with this physical number, or NONE. */
int cp_schem_graph_pin(const CpSchematic *design, size_t component,
                       const char *number);
/* The component with this display reference in the instance at path, or NONE
 * when there is no such component or more than one. */
int cp_schem_counterpart(const CpSchematic *design, const char *path,
                         const char *name);
/* The last group name of an instance path, or the project name for the root. */
const char *cp_schem_instance_name(const CpSchematic *design,
                                   const CpSchemInstance *instance);
/* An identifier from the project name, the kind and the stable identity. */
bool cp_schem_uuid(const CpSchematic *design, const char *kind,
                   const char *const *identity, size_t count,
                   char out[CP_UUID_CAP]);

#endif
