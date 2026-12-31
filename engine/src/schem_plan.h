#ifndef COPPERLINE_SCHEM_PLAN_H
#define COPPERLINE_SCHEM_PLAN_H

#include <stdbool.h>
#include <stddef.h>
#include "circuit.h"
#include "json_tree.h"
#include "part_record.h"
#include "schem_text.h"

/* The schematic plan joins one Circuit JSON file to part records. It can select
 * the style, the functional groups and the notes of a sheet, but it has no
 * coordinates. Keep docs/schematic-generation.md in step. */
enum {
    CP_PLAN_MAX_PARTS = 64,
    CP_PLAN_MAX_SHEETS = 64,
    CP_PLAN_MAX_INSTANCES = 128,
    CP_PLAN_MAX_LABELS = 512,
    CP_PLAN_FILE_CAP = 256,
    CP_PLAN_MAX_OVERRIDES = 1024,
    CP_PLAN_MAX_LAYOUTS = 64,
    CP_PLAN_MAX_GROUPS = 256,
    CP_PLAN_ROLE_CAP = 256,
    CP_PLAN_MAX_ORDER = 999,
    CP_PLAN_MAX_NOTES = 256,
    CP_PLAN_MAX_SHEET_NOTES = 32,
    CP_PLAN_REVISION_CAP = 32,
    CP_PLAN_NOTE_CAP = 401,
    CP_PLAN_NOTE_SOURCE_CAP = 64
};

typedef enum {
    CP_STYLE_SIMPLE = 0,
    CP_STYLE_OVERVIEW = 1,
    CP_STYLE_DETAIL = 2
} CpLayoutStyle;

typedef struct {
    char id[CP_PART_NAME_CAP];
    char record[CP_PLAN_FILE_CAP];
    char reviewed[CP_PLAN_FILE_CAP];
} CpPlanPart;

/* The plan or the part record applies, and not this value of the circuit. */
typedef struct {
    CpCircuitField field;
    char circuit[CP_CIRCUIT_NAME_CAP];
    char reason[CP_PART_TEXT_CAP];
} CpPlanOverride;

/* reference and value are empty when the plan does not state them. */
typedef struct {
    char component[CP_CIRCUIT_ID_CAP];
    char part[CP_PART_NAME_CAP];
    char reference[CP_NAME_CAP];
    char value[CP_NAME_CAP];
    bool fitted;
    size_t override_start;
    size_t override_count;
} CpPlanComponent;

/* The name of one net in a sheet. The net is the net of one pin. */
typedef struct {
    char name[CP_NAME_CAP];
    char component[CP_NAME_CAP];
    char pin[CP_CIRCUIT_PIN_TEXT_CAP]; /* The physical number. */
} CpPlanLabel;

typedef struct {
    char file[CP_STEM_CAP];
    char title[CP_NAME_CAP];
    size_t instance_start;
    size_t instance_count;
    size_t label_start;
    size_t label_count;
} CpPlanSheet;

/* A functional group of a sheet. The members are names of components of the
 * first instance, as in CpPlanLabel. */
typedef struct {
    char heading[CP_NAME_CAP];
    size_t member_start;
    size_t member_count;
} CpPlanGroup;

/* An engineering note of a sheet. source is the requirement or the document
 * behind it, or an empty text. */
typedef struct {
    char text[CP_PLAN_NOTE_CAP];
    char source[CP_PLAN_NOTE_SOURCE_CAP];
} CpPlanNote;

/* The style of one sheet file. sheet is its name without an extension. paper is
 * empty, or the only paper that the layout can use. */
typedef struct {
    char sheet[CP_STEM_CAP];
    CpLayoutStyle style;
    char paper[4];
    size_t group_start;
    size_t group_count;
    size_t note_start;
    size_t note_count;
} CpPlanLayout;

/* What the overviews say about one child sheet. order is 0 when the plan does
 * not state it. Blocks with a lower order are farther left. */
typedef struct {
    char instance[CP_CIRCUIT_INSTANCE_CAP];
    char role[CP_PLAN_ROLE_CAP];
    unsigned order;
} CpPlanBlock;

/* controller is empty, or the source_component_id of the part that the pin
 * index describes. */
typedef struct {
    char controller[CP_CIRCUIT_ID_CAP];
    CpPlanBlock blocks[CP_PLAN_MAX_INSTANCES];
    size_t block_count;
} CpPlanOverview;

typedef struct {
    char project[CP_STEM_CAP];
    char circuit[CP_PLAN_FILE_CAP];
    /* Empty when the plan does not state it. */
    char revision[CP_PLAN_REVISION_CAP];
    CpPlanPart parts[CP_PLAN_MAX_PARTS];
    size_t part_count;
    CpPlanComponent components[CP_CIRCUIT_MAX_COMPONENTS];
    size_t component_count;
    CpPlanOverride overrides[CP_PLAN_MAX_OVERRIDES];
    size_t override_count;
    CpPlanSheet sheets[CP_PLAN_MAX_SHEETS];
    size_t sheet_count;
    char instances[CP_PLAN_MAX_INSTANCES][CP_CIRCUIT_INSTANCE_CAP];
    size_t instance_count;
    CpPlanLabel labels[CP_PLAN_MAX_LABELS];
    size_t label_count;
    char no_connects[CP_CIRCUIT_MAX_PINS][CP_CIRCUIT_ID_CAP];
    size_t no_connect_count;
    char power_flags[CP_CIRCUIT_MAX_NETS][CP_CIRCUIT_NAME_CAP];
    size_t power_flag_count;
    CpPlanLayout layouts[CP_PLAN_MAX_LAYOUTS];
    size_t layout_count;
    CpPlanGroup groups[CP_PLAN_MAX_GROUPS];
    size_t group_count;
    CpPlanNote notes[CP_PLAN_MAX_NOTES];
    size_t note_count;
    char members[CP_CIRCUIT_MAX_COMPONENTS][CP_NAME_CAP];
    size_t member_count;
    CpPlanOverview overview;
} CpSchemPlan;

typedef struct {
    char reason[40];
    char path[CP_PART_PATH_CAP];
} CpPlanError;

/* Load one plan. Each member that the schema does not define is an error. */
bool cp_schem_plan_load(const char *text, size_t len, CpJsonTree *tree,
                        CpSchemPlan *plan, CpPlanError *error);
/* Return the index, or the count when the plan does not have the item. */
size_t cp_schem_plan_part(const CpSchemPlan *plan, const char *id);
size_t cp_schem_plan_component(const CpSchemPlan *plan, const char *component);

#endif
