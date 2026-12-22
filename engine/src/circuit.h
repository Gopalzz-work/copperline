#ifndef COPPERLINE_CIRCUIT_H
#define COPPERLINE_CIRCUIT_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"
#include "status.h"

/* Fixed budgets for the offline Circuit JSON subset and its normalized graph.
 * Keep these values in sync with docs/circuit-json.md. Validation stays
 * active in release builds. Callers own the graph and workspace storage. */
enum {
    CP_CIRCUIT_MAX_BYTES = 1048576,
    CP_CIRCUIT_MAX_RECORDS = 4096,
    CP_CIRCUIT_MAX_GROUPS = 128,
    CP_CIRCUIT_MAX_COMPONENTS = 512,
    CP_CIRCUIT_MAX_PINS = 2048,
    CP_CIRCUIT_MAX_NETS = 512,
    CP_CIRCUIT_MAX_TRACES = 2048,
    CP_CIRCUIT_MAX_UNIT_PINS = 2048,
    CP_CIRCUIT_MAX_UNITS = 32,
    CP_CIRCUIT_MAX_PIN_NUMBER = 9999,
    CP_CIRCUIT_ID_CAP = 64,
    CP_CIRCUIT_PIN_TEXT_CAP = 16,
    CP_CIRCUIT_NAME_CAP = CP_NAME_CAP,
    CP_CIRCUIT_TYPE_CAP = CP_NAME_CAP,
    CP_CIRCUIT_INSTANCE_CAP = CP_INSTANCE_CAP,
    CP_CIRCUIT_MAX_HIERARCHY = CP_MAX_JSON_DEPTH,
    CP_CIRCUIT_MAX_STATEMENTS = 4096,
    CP_CIRCUIT_MAX_COMPONENT_STATEMENTS = 64
};

/* A field of a source_component that states a part number or a value. */
typedef enum {
    CP_FIELD_PART_NUMBER = 0,
    CP_FIELD_SUPPLIER_NUMBER,
    CP_FIELD_RESISTANCE,
    CP_FIELD_CAPACITANCE,
    CP_FIELD_INDUCTANCE,
    CP_FIELD_FREQUENCY,
    CP_FIELD_DISPLAY_RESISTANCE,
    CP_FIELD_DISPLAY_CAPACITANCE,
    CP_FIELD_DISPLAY_INDUCTANCE,
    CP_FIELD_DISPLAY_FREQUENCY,
    CP_FIELD_DISPLAY_VALUE,
    CP_FIELD_VOLTAGE,
    CP_FIELD_CURRENT,
    CP_FIELD_CAPACITY,
    CP_FIELD_VOLTAGE_RATING,
    CP_FIELD_CURRENT_RATING,
    CP_FIELD_MAX_VOLTAGE_RATING,
    CP_FIELD_MAX_CURRENT_RATING,
    CP_FIELD_MAX_RESISTANCE,
    CP_FIELD_LOAD_CAPACITANCE,
    CP_FIELD_SERIES_RESISTANCE,
    CP_FIELD_DISPLAY_MAX_RESISTANCE,
    CP_FIELD_DISPLAY_LOAD_CAPACITANCE,
    CP_CIRCUIT_FIELD_COUNT
} CpCircuitField;

/* The exact text of one statement. A number keeps its JSON digits. supplier is
 * empty for each field other than supplier_part_numbers. */
typedef struct {
    CpCircuitField field;
    char supplier[CP_CIRCUIT_ID_CAP];
    char text[CP_CIRCUIT_NAME_CAP];
} CpCircuitStatement;

typedef struct {
    char source_component_id[CP_CIRCUIT_ID_CAP];
    char instance_path[CP_CIRCUIT_INSTANCE_CAP];
    char display_reference[CP_CIRCUIT_NAME_CAP];
    unsigned unit_count;
    bool stated_numbers; /* A copperline_pin_numbers record names the pins. */
    size_t statement_start;
    size_t statement_count;
} CpCircuitComponent;

typedef struct {
    char source_port_id[CP_CIRCUIT_ID_CAP];
    unsigned pin_number;
    /* The physical number, for example A1. Without a copperline_pin_numbers
     * record it is the decimal text of pin_number. */
    char number[CP_CIRCUIT_PIN_TEXT_CAP];
    unsigned unit;
    unsigned component_index;
    int net_index; /* -1 when the pin has no trace. */
} CpCircuitPin;

typedef struct {
    char source_net_id[CP_CIRCUIT_ID_CAP];
    char name[CP_CIRCUIT_NAME_CAP];
    unsigned pin_start;
    unsigned pin_count;
} CpCircuitNet;

typedef struct {
    CpCircuitComponent components[CP_CIRCUIT_MAX_COMPONENTS];
    size_t component_count;
    CpCircuitPin pins[CP_CIRCUIT_MAX_PINS];
    size_t pin_count;
    CpCircuitNet nets[CP_CIRCUIT_MAX_NETS];
    size_t net_count;
    unsigned net_pins[CP_CIRCUIT_MAX_PINS];
    size_t net_pin_count;
    CpCircuitStatement statements[CP_CIRCUIT_MAX_STATEMENTS];
    size_t statement_count;
} CpCircuitGraph;

/* Parser staging and build storage. The caller must provide fixed storage;
 * the module does not allocate, write files or use global mutable state. */
typedef struct {
    char source_group_id[CP_CIRCUIT_ID_CAP];
    char name[CP_CIRCUIT_NAME_CAP];
    char parent_id[CP_CIRCUIT_ID_CAP];
    bool has_parent;
    /* Stated subcircuit ownership. An empty string states nothing. */
    char subcircuit_id[CP_CIRCUIT_ID_CAP];
    char parent_subcircuit_id[CP_CIRCUIT_ID_CAP];
    int subcircuit_group; /* Nearest group that states an ID, or -1. */
    char path[CP_CIRCUIT_INSTANCE_CAP];
} CpCircuitGroupRecord;

typedef struct {
    char source_component_id[CP_CIRCUIT_ID_CAP];
    char name[CP_CIRCUIT_NAME_CAP];
    char group_id[CP_CIRCUIT_ID_CAP];
    bool has_group;
    char subcircuit_id[CP_CIRCUIT_ID_CAP];
    unsigned unit_count;
    size_t statement_start;
    size_t statement_count;
} CpCircuitComponentRecord;

typedef struct {
    char source_port_id[CP_CIRCUIT_ID_CAP];
    char component_id[CP_CIRCUIT_ID_CAP];
    char subcircuit_id[CP_CIRCUIT_ID_CAP];
    unsigned pin_number;
} CpCircuitPortRecord;

typedef struct {
    char source_net_id[CP_CIRCUIT_ID_CAP];
    char name[CP_CIRCUIT_NAME_CAP];
} CpCircuitNetRecord;

typedef struct {
    char trace_id[CP_CIRCUIT_ID_CAP];
    char port_id[CP_CIRCUIT_ID_CAP];
    char net_id[CP_CIRCUIT_ID_CAP];
} CpCircuitTraceRecord;

typedef struct {
    char component_id[CP_CIRCUIT_ID_CAP];
    unsigned unit;
    unsigned pin_number;
} CpCircuitUnitPinRecord;

typedef struct {
    char component_id[CP_CIRCUIT_ID_CAP];
    unsigned pin_number; /* 0 when the entry does not state it. */
    char number[CP_CIRCUIT_PIN_TEXT_CAP];
} CpCircuitPinTextRecord;

typedef struct {
    CpCircuitGroupRecord groups[CP_CIRCUIT_MAX_GROUPS];
    size_t group_count;
    CpCircuitComponentRecord components[CP_CIRCUIT_MAX_COMPONENTS];
    size_t component_count;
    CpCircuitPortRecord ports[CP_CIRCUIT_MAX_PINS];
    size_t port_count;
    CpCircuitNetRecord nets[CP_CIRCUIT_MAX_NETS];
    size_t net_count;
    CpCircuitTraceRecord traces[CP_CIRCUIT_MAX_TRACES];
    size_t trace_count;
    CpCircuitUnitPinRecord unit_pins[CP_CIRCUIT_MAX_UNIT_PINS];
    size_t unit_pin_count;
    char mapping_ids[CP_CIRCUIT_MAX_COMPONENTS][CP_CIRCUIT_ID_CAP];
    size_t mapping_count;
    CpCircuitPinTextRecord pin_texts[CP_CIRCUIT_MAX_PINS];
    size_t pin_text_count;
    char numbered_ids[CP_CIRCUIT_MAX_COMPONENTS][CP_CIRCUIT_ID_CAP];
    size_t numbered_count;
    CpCircuitStatement statements[CP_CIRCUIT_MAX_STATEMENTS];
    size_t statement_count;
    bool statement_error;
    bool statement_limit;
    /* Bounded decoded scratch for overlong type classification and builder
     * error detection. */
    char type_text[CP_CIRCUIT_MAX_BYTES + 1U];
} CpCircuitWorkspace;

void cp_circuit_graph_init(CpCircuitGraph *graph);
void cp_circuit_workspace_init(CpCircuitWorkspace *workspace);

/* Parse and normalize one offline Circuit JSON document. On success the
 * graph contains the complete deterministic connectivity graph and error is
 * cleared. On failure the graph is empty and error describes the first
 * rejection. No partial graph is emitted. */
bool cp_circuit_import_json(const char *text, size_t len,
                            CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error);

/* The name of the field in the document. */
const char *cp_circuit_field_name(CpCircuitField field);

int cp_circuit_find_component(const CpCircuitGraph *graph,
                              const char *instance_path,
                              const char *component_id);
int cp_circuit_find_component_id(const CpCircuitGraph *graph,
                                 const char *component_id);
int cp_circuit_find_pin(const CpCircuitGraph *graph,
                        const char *instance_path,
                        const char *component_id,
                        unsigned pin_number);
int cp_circuit_find_port(const CpCircuitGraph *graph,
                         const char *source_port_id);
int cp_circuit_find_net(const CpCircuitGraph *graph, const char *name);
/* Returns the pin index at position in a net, or -1 on invalid input. */
int cp_circuit_net_pin(const CpCircuitGraph *graph, size_t net_index, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t position);

#endif
