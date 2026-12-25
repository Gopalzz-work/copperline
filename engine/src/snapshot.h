#ifndef COPPERLINE_SNAPSHOT_H
#define COPPERLINE_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cp_limits.h"

/* One statement about a schematic that two sides of a comparison share: the
 * expectation, or what KiCad read from a project. The identity of a component
 * is the instance path and the UUID of its units. The identity of a pin is its
 * component and its physical number. A reference is only a name. */
enum {
    CP_SNAP_TEXT_BYTES = 8388608,
    CP_SNAP_MAX_SHEETS = CP_MAX_SHEETS,
    CP_SNAP_MAX_COMPONENTS = CP_MAX_PARTS,
    CP_SNAP_MAX_UNITS = CP_MAX_PARTS,
    CP_SNAP_MAX_FIELDS = 32768,
    CP_SNAP_MAX_PINS = 65536,
    CP_SNAP_MAX_NETS = 65536,
    CP_SNAP_MAX_FINDINGS = 8192,
    /* Each finding can have the list of a net with nine items. */
    CP_SNAP_MAX_ITEMS = 9 * CP_SNAP_MAX_FINDINGS,
    CP_SNAP_MAX_IGNORED = 128,
    CP_SNAP_MAX_SETTINGS = 512,
    CP_SNAP_MAX_FILES = CP_MAX_TREE_FILES,
    CP_SNAP_NONE = -1
};

/* An offset in the text store. 0 is the empty text. */
typedef size_t CpSnapText;

typedef struct {
    size_t start;
    size_t count;
} CpSnapRange;

/* path has the UUID of the root sheet and of each sheet symbol below it. */
typedef struct {
    CpSnapText path;
    CpSnapText name;
    CpSnapText file;
} CpSnapSheet;

/* path is the path of the sheet and the UUID of the placed symbol. */
typedef struct {
    CpSnapText path;
    unsigned number;
} CpSnapUnit;

typedef struct {
    CpSnapText name;
    CpSnapText value;
} CpSnapField;

typedef struct {
    CpSnapText reference;
    CpSnapText value;
    CpSnapText footprint;
    CpSnapText library;
    bool fitted;
    bool in_bom;
    bool on_board;
    CpSnapRange units;
    CpSnapRange fields;
} CpSnapComponent;

/* type and function are empty if this side does not state them. */
typedef struct {
    size_t component;
    size_t net;
    CpSnapText number;
    CpSnapText function;
    CpSnapText type;
    bool no_connect;
} CpSnapPin;

typedef struct {
    CpSnapText name;
    CpSnapText net_class;
    size_t pins;
} CpSnapNet;

/* Positions are in nanometres. */
typedef struct {
    CpSnapText uuid;
    CpSnapText text;
    int64_t x;
    int64_t y;
} CpSnapItem;

/* One finding of the electrical rules check. sheet is an instance path. state is
 * a hash of the inputs that the rule reads, or a word that says why they are not
 * sure, with the digest of all files. It is empty for an expectation of an earlier
 * version. */
typedef struct {
    CpSnapText state;
    CpSnapText rule;
    CpSnapText severity;
    CpSnapText sheet;
    CpSnapText text;
    bool excluded;
    CpSnapRange items;
} CpSnapFinding;

/* An input file or a drawing, and the hash of its bytes. */
typedef struct {
    CpSnapText name;
    CpSnapText hash;
} CpSnapFile;

/* The has_ members say which optional statements this side makes. */
typedef struct {
    CpSnapSheet sheets[CP_SNAP_MAX_SHEETS];
    size_t sheet_count;
    CpSnapComponent components[CP_SNAP_MAX_COMPONENTS];
    size_t component_count;
    CpSnapUnit units[CP_SNAP_MAX_UNITS];
    size_t unit_count;
    CpSnapField fields[CP_SNAP_MAX_FIELDS];
    size_t field_count;
    CpSnapPin pins[CP_SNAP_MAX_PINS];
    size_t pin_count;
    CpSnapNet nets[CP_SNAP_MAX_NETS];
    size_t net_count;
    CpSnapFinding findings[CP_SNAP_MAX_FINDINGS];
    size_t finding_count;
    CpSnapItem items[CP_SNAP_MAX_ITEMS];
    size_t item_count;
    CpSnapText ignored[CP_SNAP_MAX_IGNORED];
    size_t ignored_count;
    /* The settings of the rules check that are not the defaults of KiCad. */
    CpSnapField settings[CP_SNAP_MAX_SETTINGS];
    size_t setting_count;
    CpSnapFile drawings[CP_SNAP_MAX_FILES];
    size_t drawing_count;
    bool has_findings;
    bool all_fields;
    /* The digest of the files and the libraries of this side, or empty. */
    CpSnapText digest;
    char text[CP_SNAP_TEXT_BYTES];
    size_t text_used;
    bool overflow;
} CpSnapshot;

void cp_snap_reset(CpSnapshot *snapshot);
const char *cp_snap_text(const CpSnapshot *snapshot, CpSnapText text);
/* Store a text. A text that does not fit sets overflow and gives 0. */
CpSnapText cp_snap_store(CpSnapshot *snapshot, const char *text);
/* Store "<path>/<uuid>". */
CpSnapText cp_snap_store_path(CpSnapshot *snapshot, const char *path,
                              const char *uuid);
/* Each function appends one empty item, or sets overflow and gives NULL. */
CpSnapSheet *cp_snap_add_sheet(CpSnapshot *snapshot);
CpSnapComponent *cp_snap_add_component(CpSnapshot *snapshot);
CpSnapPin *cp_snap_add_pin(CpSnapshot *snapshot);
CpSnapNet *cp_snap_add_net(CpSnapshot *snapshot);
CpSnapFinding *cp_snap_add_finding(CpSnapshot *snapshot);
/* The new item belongs to the last component or the last finding. */
CpSnapUnit *cp_snap_add_unit(CpSnapshot *snapshot);
CpSnapField *cp_snap_add_field(CpSnapshot *snapshot);
CpSnapItem *cp_snap_add_item(CpSnapshot *snapshot);
bool cp_snap_add_ignored(CpSnapshot *snapshot, const char *key);
bool cp_snap_add_setting(CpSnapshot *snapshot, const char *name,
                         const char *value);
bool cp_snap_add_drawing(CpSnapshot *snapshot, const char *name,
                         const char *hash);

/* Replace the findings, the ignored rules and the settings of the rules check
 * with those of another snapshot. */
bool cp_snap_take_findings(CpSnapshot *snapshot, const CpSnapshot *source);

/* The orders of a comparison. Each one ends with the index. The context is the
 * snapshot. */
int cp_snap_order_reference(const void *snapshot, size_t left, size_t right);
int cp_snap_order_unit(const void *snapshot, size_t left, size_t right);
int cp_snap_order_pin(const void *snapshot, size_t left, size_t right);
int cp_snap_order_sheet(const void *snapshot, size_t left, size_t right);
int cp_snap_order_ignored(const void *snapshot, size_t left, size_t right);
int cp_snap_order_net(const void *snapshot, size_t left, size_t right);
int cp_snap_order_drawing(const void *snapshot, size_t left, size_t right);

/* Binary search in a sorted list. The result is an item, or CP_SNAP_NONE. */
int cp_snap_find_reference(const CpSnapshot *snapshot, const size_t *order,
                           const char *reference);
int cp_snap_find_unit(const CpSnapshot *snapshot, const size_t *order,
                      const char *path);
int cp_snap_find_pin(const CpSnapshot *snapshot, const size_t *order,
                     size_t component, const char *number);

int cp_snap_find_net(const CpSnapshot *snapshot, const size_t *order,
                     const char *name);

#endif
