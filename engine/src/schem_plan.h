#ifndef COPPERLINE_SCHEM_PLAN_H
#define COPPERLINE_SCHEM_PLAN_H

#include <stdbool.h>
#include <stddef.h>
#include "circuit.h"
#include "json_tree.h"
#include "part_record.h"
#include "schem_text.h"

/* The schematic plan joins one Circuit JSON file to part records. It has no
 * coordinates. Keep docs/schematic-generation.md in step. */
enum {
    CP_PLAN_MAX_PARTS = 64,
    CP_PLAN_MAX_SHEETS = 64,
    CP_PLAN_MAX_INSTANCES = 128,
    CP_PLAN_MAX_LABELS = 512,
    CP_PLAN_FILE_CAP = 256,
    CP_PLAN_MAX_OVERRIDES = 1024
};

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

typedef struct {
    char project[CP_STEM_CAP];
    char circuit[CP_PLAN_FILE_CAP];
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
