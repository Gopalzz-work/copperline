#ifndef COPPERLINE_SNAPSHOT_COMPARE_H
#define COPPERLINE_SNAPSHOT_COMPARE_H

#include <stdbool.h>
#include <stddef.h>
#include "snapshot.h"

enum {
    CP_COMPARE_STORED = 512,
    CP_COMPARE_TEXT_CAP = 512,
    CP_COMPARE_FIELDS = 256
};

/* The parts of a check. Each one has its own result. */
typedef enum {
    CP_PART_HIERARCHY = 0,
    CP_PART_COMPONENTS = 1,
    CP_PART_FIELDS = 2,
    CP_PART_FITTED = 3,
    CP_PART_CONNECTIVITY = 4,
    CP_PART_FINDINGS = 5,
    CP_PART_DRAWINGS = 6,
    CP_PART_IDENTIFIERS = 7,
    CP_PART_PLACEMENT = 8,
    CP_PART_FILES = 9,
    CP_PART_RESAVE = 10,
    CP_PART_COUNT = 11
} CpComparePart;

typedef enum {
    CP_DIFF_SHEET_MISSING = 0,
    CP_DIFF_SHEET_EXTRA,
    CP_DIFF_SHEET_FILE,
    CP_DIFF_SHEET_NAME,
    CP_DIFF_COMPONENT_MISSING,
    CP_DIFF_COMPONENT_EXTRA,
    CP_DIFF_UNITS,
    CP_DIFF_REFERENCE,
    CP_DIFF_VALUE,
    CP_DIFF_FOOTPRINT,
    CP_DIFF_LIBRARY,
    CP_DIFF_FIELD_MISSING,
    CP_DIFF_FIELD_EXTRA,
    CP_DIFF_FIELD_VALUE,
    CP_DIFF_FITTED,
    CP_DIFF_BOM,
    CP_DIFF_BOARD_USE,
    CP_DIFF_PIN_MISSING,
    CP_DIFF_PIN_EXTRA,
    CP_DIFF_PIN_DEFINITION,
    CP_DIFF_NO_CONNECT,
    CP_DIFF_NET_SPLIT,
    CP_DIFF_NET_JOINED,
    CP_DIFF_PIN_MOVED,
    CP_DIFF_NET_NAME,
    CP_DIFF_NET_NAME_MOVED,
    CP_DIFF_NET_CLASS,
    CP_DIFF_FINDING_NEW,
    CP_DIFF_FINDING_FIXED,
    CP_DIFF_EXCLUSION_ADDED,
    CP_DIFF_EXCLUSION_REMOVED,
    CP_DIFF_RULE_IGNORED,
    CP_DIFF_RULE_ACTIVE,
    CP_DIFF_RULE_SETTING,
    CP_DIFF_DRAWING_MISSING,
    CP_DIFF_DRAWING_EXTRA,
    CP_DIFF_DRAWING_CHANGED,
    CP_DIFF_ID_INVALID,
    CP_DIFF_ID_REPEATED,
    CP_DIFF_ID_MISSING,
    CP_DIFF_ID_ADDED,
    CP_DIFF_OBJECT_MISSING,
    CP_DIFF_OBJECT_EXTRA,
    CP_DIFF_OBJECT_MOVED,
    CP_DIFF_OBJECT_TEXT,
    CP_DIFF_LINES,
    CP_DIFF_OBJECT_FIELD,
    CP_DIFF_OBJECT_STATE,
    CP_DIFF_UNIT_STATE,
    CP_DIFF_FILE_FORMAT,
    CP_DIFF_FILE_CHANGED,
    CP_DIFF_FILE_MISSING,
    CP_DIFF_FILE_EXTRA,
    CP_DIFF_FILE_UNCONFIRMED,
    CP_DIFF_KIND_COUNT
} CpDiffKind;

/* A note does not change a verdict. A review item needs the decision of a
 * person. A blocking item fails the check. */
typedef enum {
    CP_LEVEL_NOTE = 0,
    CP_LEVEL_REVIEW = 1,
    CP_LEVEL_BLOCKING = 2
} CpDiffLevel;

/* The level of one kind depends on the purpose of the comparison. */
typedef enum {
    CP_COMPARE_DESIGN = 0,
    CP_COMPARE_UPGRADE = 1
} CpComparePurpose;

/* pins has the names of the pins with one line feed between two pins. A long
 * text ends with "...", and pin_count is always the full number. */
typedef struct {
    CpDiffKind kind;
    CpDiffLevel level;
    char subject[CP_COMPARE_TEXT_CAP];
    char path[CP_COMPARE_TEXT_CAP];
    char expected[CP_COMPARE_TEXT_CAP];
    char actual[CP_COMPARE_TEXT_CAP];
    char pins[CP_COMPARE_TEXT_CAP];
    size_t pin_count;
} CpDifference;

typedef enum {
    CP_FINDING_NEW = 0,
    CP_FINDING_UNCHANGED = 1,
    CP_FINDING_MOVED = 2,
    CP_FINDING_EXCLUDED = 3,
    CP_FINDING_FIXED = 4,
    CP_FINDING_CLASSES = 5
} CpFindingClass;

/* The counts include the differences that are not in the list. compared is
 * the number of items that both sides have. */
typedef struct {
    CpComparePurpose purpose;
    CpDifference items[CP_COMPARE_STORED];
    size_t stored;
    size_t count;
    size_t blocking;
    size_t review;
    size_t compared[CP_PART_COUNT];
    size_t part_differences[CP_PART_COUNT];
    size_t part_blocking[CP_PART_COUNT];
    size_t part_review[CP_PART_COUNT];
    size_t classes[CP_FINDING_CLASSES];
} CpComparison;

/* The pins of one expected net that are on one actual net. */
typedef struct {
    size_t left;
    size_t right;
    size_t first;
    size_t count;
} CpNetGroup;

typedef struct {
    size_t left_units[CP_SNAP_MAX_UNITS];
    size_t right_units[CP_SNAP_MAX_UNITS];
    int component_map[CP_SNAP_MAX_COMPONENTS];
    bool component_used[CP_SNAP_MAX_COMPONENTS];
    size_t right_pins[CP_SNAP_MAX_PINS];
    int pin_map[CP_SNAP_MAX_PINS];
    bool pin_used[CP_SNAP_MAX_PINS];
    size_t pin_order[CP_SNAP_MAX_PINS];
    CpNetGroup groups[CP_SNAP_MAX_PINS];
    size_t group_order[CP_SNAP_MAX_PINS];
    int left_net[CP_SNAP_MAX_NETS];
    int right_net[CP_SNAP_MAX_NETS];
    bool left_automatic[CP_SNAP_MAX_NETS];
    bool right_automatic[CP_SNAP_MAX_NETS];
    size_t left_names[CP_SNAP_MAX_NETS];
    size_t right_names[CP_SNAP_MAX_NETS];
    size_t left_list[CP_SNAP_MAX_FINDINGS];
    size_t right_list[CP_SNAP_MAX_FINDINGS];
    size_t item_order[CP_SNAP_MAX_ITEMS];
    size_t item_owner[CP_SNAP_MAX_ITEMS];
    CpSnapItem items[CP_SNAP_MAX_ITEMS];
    /* The class of each finding of the actual side, and true for each expected
     * finding that KiCad still reports. */
    CpFindingClass right_class[CP_SNAP_MAX_FINDINGS];
    bool left_found[CP_SNAP_MAX_FINDINGS];
} CpCompareWork;

const char *cp_diff_name(CpDiffKind kind);
CpComparePart cp_diff_part(CpDiffKind kind);
const char *cp_compare_part_name(CpComparePart part);
const char *cp_finding_class_name(CpFindingClass class_of);

void cp_compare_reset(CpComparison *comparison, CpComparePurpose purpose);
/* Record one difference. NULL is an empty text. */
CpDifference *cp_compare_add(CpComparison *comparison, CpDiffKind kind,
                             const char *subject, const char *expected,
                             const char *actual);

/* Compare the sheets, components, fields, fitted states and connected pins. */
void cp_compare_design(const CpSnapshot *expected, const CpSnapshot *actual,
                       CpCompareWork *work, CpComparison *comparison);
/* KiCad reports a symbol that is off the grid at one of its pins. Without UUIDs
 * in the file, this is another pin in each run. Name only the symbol in such an
 * item. Call this after the random UUIDs are removed. */
void cp_findings_settle(CpSnapshot *snapshot);
/* Compare the findings, the ignored rules and the settings by identity. The
 * items of each finding are put into a fixed order first. */
void cp_compare_findings(CpSnapshot *expected, CpSnapshot *actual,
                         CpCompareWork *work, CpComparison *comparison);
void cp_compare_drawings(const CpSnapshot *expected, const CpSnapshot *actual,
                         CpCompareWork *work, CpComparison *comparison);

#endif
