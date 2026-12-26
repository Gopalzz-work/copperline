#ifndef COPPERLINE_FAB_PROFILE_H
#define COPPERLINE_FAB_PROFILE_H

#include "fab_json.h"
#include "fab_result.h"

enum {
    CP_FAB_LIMIT_COUNT = CP_FAB_CHECK_COUNT - CP_FAB_BOARD_LENGTH,
    /* The position tolerance of a hole. It is not a check of its own. */
    CP_FAB_HOLE_POSITION = CP_FAB_LIMIT_COUNT,
    CP_FAB_LIMIT_IDS = CP_FAB_LIMIT_COUNT + 1,
    CP_FAB_MAX_ROWS = 256,
    CP_FAB_MAX_BOARDS = 16,
    CP_FAB_MAX_SOURCES = 16,
    CP_FAB_MAX_VALUES = 16,
    CP_FAB_MAX_FIELDS = 8,
    CP_FAB_ID_CAP = 48,
    CP_FAB_TEXT_CAP = 256,
    CP_FAB_DATE_CAP = 11
};

typedef struct {
    char id[CP_FAB_ID_CAP];
    char document[CP_FAB_TEXT_CAP];
    char read[CP_FAB_DATE_CAP];
} CpFabSource;

/* One kind of board that the limits can name. The copper is in 10^-6 oz. */
typedef struct {
    char id[CP_FAB_ID_CAP];
    uint32_t layers_min;
    uint32_t layers_max;
    int32_t outer;
    int32_t inner[CP_FAB_MAX_VALUES];
    size_t inner_count;
} CpFabBoardClass;

/* One limit. All lengths are in nanometres. A tolerance has plus and minus.
 * boards has one bit for each kind of board. */
typedef struct {
    size_t id;
    uint32_t boards;
    CpFabNumber min;
    CpFabNumber max;
    CpFabNumber recommended;
    CpFabNumber plus;
    CpFabNumber minus;
    /* The limit is only for thinner boards. It replaces the limit without it. */
    CpFabNumber thinner_than;
    int32_t values[CP_FAB_MAX_VALUES];
    size_t value_count;
    size_t source;
    char evidence[CP_FAB_TEXT_CAP];
} CpFabLimit;

typedef struct {
    char process[CP_FAB_TEXT_CAP];
    char revision[CP_FAB_ID_CAP];
    CpFabSource sources[CP_FAB_MAX_SOURCES];
    size_t source_count;
    CpFabBoardClass boards[CP_FAB_MAX_BOARDS];
    size_t board_count;
    CpFabLimit rows[CP_FAB_MAX_ROWS];
    size_t row_count;
    char fields[CP_FAB_MAX_FIELDS][CP_FAB_ID_CAP];
    size_t field_count;
    /* The kind of board of cp_fab_profile_select, or CP_FAB_MAX_BOARDS. */
    size_t selected;
    /* The thickness of the board in nm, or 0 when it is not known. */
    int32_t thickness;
} CpFabProfile;

/* The copper of a board: the number of layers and the thickness in nm. inner
 * is 0 when there are no inner layers. */
typedef struct {
    uint32_t layers;
    int32_t outer;
    int32_t inner;
    /* Two outer or two inner layers have different copper. */
    bool mixed;
} CpFabStack;

/* Read and check a complete fabrication profile. */
bool cp_fab_profile_read(const char *text, size_t len, CpJsonTree *tree,
                         CpFabProfile *profile, CpError *error);
/* Select the kind of board. Return false when the profile does not have it:
 * then no limit applies. */
bool cp_fab_profile_select(CpFabProfile *profile, const CpFabStack *stack, int32_t thickness);
/* The limit for the selected board, or NULL when the profile does not state
 * it. id is CP_FAB_HOLE_POSITION or a check minus CP_FAB_BOARD_LENGTH. */
const CpFabLimit *cp_fab_profile_limit(const CpFabProfile *profile, size_t id);
const CpFabLimit *cp_fab_check_limit(const CpFabProfile *profile, CpFabCheckId check);

#endif
