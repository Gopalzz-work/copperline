#ifndef COPPERLINE_FAB_RESULT_H
#define COPPERLINE_FAB_RESULT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The checks of a fabrication package. The limits come last, and each one is
 * also the name of a field in the fabrication profile. */
typedef enum {
    CP_FAB_FILES = 0,
    CP_FAB_RECORD,
    CP_FAB_LAYERS,
    CP_FAB_EXPORT,
    CP_FAB_DRILL,
    CP_FAB_CONNECTIONS,
    CP_FAB_COPPER,
    CP_FAB_OUTLINE,
    CP_FAB_OPENINGS,
    CP_FAB_PLACEMENT,
    CP_FAB_ROTATION,
    CP_FAB_BOM,
    CP_FAB_TEST_ACCESS,
    CP_FAB_KICAD,
    CP_FAB_BOARD_LENGTH,
    CP_FAB_BOARD_WIDTH,
    CP_FAB_BOARD_THICKNESS,
    CP_FAB_TRACK_WIDTH,
    CP_FAB_CLEARANCE,
    CP_FAB_HOLE_SIZE,
    CP_FAB_NPTH_HOLE_SIZE,
    CP_FAB_SLOT_WIDTH,
    CP_FAB_NPTH_SLOT_WIDTH,
    CP_FAB_VIA_DIAMETER,
    CP_FAB_ANNULAR_WIDTH,
    CP_FAB_VIA_ANNULAR_WIDTH,
    CP_FAB_HOLE_TO_HOLE,
    CP_FAB_VIA_HOLE_TO_HOLE,
    CP_FAB_HOLE_CLEARANCE,
    CP_FAB_VIA_HOLE_CLEARANCE,
    CP_FAB_NPTH_HOLE_CLEARANCE,
    CP_FAB_INNER_HOLE_CLEARANCE,
    CP_FAB_INNER_VIA_HOLE_CLEARANCE,
    CP_FAB_EDGE_CLEARANCE,
    CP_FAB_SILK_LINE_WIDTH,
    CP_FAB_SILK_CLEARANCE,
    CP_FAB_PLATED_HOLE_TOLERANCE,
    CP_FAB_NPTH_HOLE_TOLERANCE,
    CP_FAB_CHECK_COUNT
} CpFabCheckId;

enum {
    CP_FAB_MAX_FINDINGS = 1024,
    CP_FAB_CHECK_FINDINGS = 8,
    /* A person must examine each unknown rotation, so list more of them. */
    CP_FAB_ROTATION_FINDINGS = 128,
    CP_FAB_OBJECT_CAP = 160
};

typedef enum {
    CP_FAB_PASS = 0,
    CP_FAB_FAIL = 1,
    CP_FAB_NOT_CHECKED = 2,
    CP_FAB_NOT_APPLICABLE = 3
} CpFabState;

typedef enum {
    CP_FAB_CODE_NONE = 0,
    /* Failures. */
    CP_FAB_MISSING_FILE,
    CP_FAB_DUPLICATE_FILE,
    CP_FAB_UNEXPECTED_FILE,
    CP_FAB_UNREADABLE_FILE,
    CP_FAB_HASH_MISMATCH,
    CP_FAB_NOT_IN_RECORD,
    CP_FAB_BOARD_CHANGED,
    CP_FAB_JOB_MISMATCH,
    CP_FAB_LAYER_ORDER,
    CP_FAB_OTHER_EXPORT,
    CP_FAB_HOLE_MISSING,
    CP_FAB_HOLE_EXTRA,
    CP_FAB_POINT_WITHOUT_COPPER,
    CP_FAB_POINT_MISSING,
    CP_FAB_OPEN_NET,
    CP_FAB_SHORT,
    CP_FAB_TRACK_MISSING,
    CP_FAB_FILL_DIFFERS,
    CP_FAB_VIA_DIFFERS,
    CP_FAB_PAD_DIFFERS,
    CP_FAB_COPPER_EXTRA,
    CP_FAB_NET_DIFFERS,
    CP_FAB_OUTLINE_MISSING,
    CP_FAB_OUTLINE_EXTRA,
    CP_FAB_OPENING_MISSING,
    CP_FAB_OPENING_EXTRA,
    CP_FAB_PART_MISSING,
    CP_FAB_PART_EXTRA,
    CP_FAB_PART_POSITION,
    CP_FAB_PART_SIDE,
    CP_FAB_PART_ROTATION,
    CP_FAB_PART_NOT_FITTED,
    CP_FAB_PART_VALUE,
    CP_FAB_PIN_1,
    CP_FAB_BOM_PART_MISSING,
    CP_FAB_BOM_PART_EXTRA,
    CP_FAB_BOM_FIELD_EMPTY,
    CP_FAB_BOM_FOOTPRINT,
    CP_FAB_BOM_QUANTITY,
    CP_FAB_NO_TEST_ACCESS,
    CP_FAB_BELOW_LIMIT,
    CP_FAB_ABOVE_LIMIT,
    CP_FAB_NOT_OFFERED,
    CP_FAB_OUTSIDE_BOARD,
    CP_FAB_OPEN_OUTLINE,
    CP_FAB_CONTENT_DIFFERS,
    /* Reasons for NOT CHECKED. */
    CP_FAB_NOT_RUN,
    CP_FAB_NOTHING_EXAMINED,
    CP_FAB_MISSING_INPUT,
    CP_FAB_MISSING_LIMIT,
    CP_FAB_BLOCKED_BY_FILE,
    CP_FAB_CLEAR_IMAGE,
    CP_FAB_OUTLINE_FORM,
    CP_FAB_ARC_RADIUS,
    CP_FAB_ROUNDED_COORDINATES,
    CP_FAB_COPPER_GRAPHICS,
    CP_FAB_COPPER_SHAPE,
    CP_FAB_OPENING_GRAPHICS,
    CP_FAB_OPENING_SIZE,
    CP_FAB_LEGEND_POSITION,
    CP_FAB_UNKNOWN_ROTATION,
    CP_FAB_NO_REVIEW,
    CP_FAB_NO_DIRECTION,
    CP_FAB_LIMIT_REACHED,
    CP_FAB_NO_KICAD_PROOF,
    CP_FAB_CODE_COUNT
} CpFabCode;

typedef struct {
    CpFabCheckId check;
    CpFabCode code;
    /* The object is not examined. Without this, the finding is a failure. */
    bool open;
    char object[CP_FAB_OBJECT_CAP];
    char other[CP_FAB_OBJECT_CAP];
    /* A position in a file is first relative to the origin of the file. */
    bool has_position;
    bool in_file;
    int32_t x;
    int32_t y;
    bool has_values;
    int32_t measured;
    int32_t limit;
} CpFabFinding;

/* examined counts the objects of the check. A check without an object is never
 * a pass. */
typedef struct {
    bool run;
    size_t examined;
    size_t failed;
    size_t skipped;
    size_t advised;
    size_t listed;
    size_t listed_open;
    CpFabCode reason;
    char reason_object[CP_FAB_OBJECT_CAP];
    bool has_least;
    int32_t least;
} CpFabCheckResult;

typedef struct {
    CpFabCheckResult checks[CP_FAB_CHECK_COUNT];
    CpFabFinding findings[CP_FAB_MAX_FINDINGS];
    size_t finding_count;
    /* NULL, or the place that says that the searches took too many steps. */
    const bool *search_ended;
} CpFabResults;

void cp_fab_results_init(CpFabResults *results);
/* Start a finding with empty values. */
void cp_fab_finding_init(CpFabFinding *finding, CpFabCheckId check, CpFabCode code);
/* Copy a text to a finding. A long text loses its end. */
void cp_fab_text(char out[CP_FAB_OBJECT_CAP], const char *text);
/* The result of this check needs the search for objects near each other. */
bool cp_fab_needs_search(CpFabCheckId check);
/* A search ended before it found everything, and this check needs it. */
bool cp_fab_search_ended(const CpFabResults *results, CpFabCheckId check);
/* Add a failure. Each check lists its first findings and counts all of them. A
 * failure that a search without its end can cause is not a failure: the check is
 * then not checked. */
void cp_fab_fail(CpFabResults *results, const CpFabFinding *finding);
/* Add an object that the check cannot examine. The check is then not checked. */
void cp_fab_skip(CpFabResults *results, const CpFabFinding *finding);
/* Record why a check is not complete. The first reason stays. */
void cp_fab_block(CpFabResults *results, CpFabCheckId check, CpFabCode reason,
                  const char *object);
CpFabState cp_fab_state(const CpFabResults *results, CpFabCheckId check);
/* The reason for NOT CHECKED. */
CpFabCode cp_fab_reason(const CpFabResults *results, CpFabCheckId check);

const char *cp_fab_check_name(CpFabCheckId check);
const char *cp_fab_state_name(CpFabState state);
const char *cp_fab_code_name(CpFabCode code);
const char *cp_fab_code_message(CpFabCode code);
const char *cp_fab_code_next(CpFabCode code);

#endif
