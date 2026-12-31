#ifndef COPPERLINE_REFERENCE_CHECK_H
#define COPPERLINE_REFERENCE_CHECK_H

#include <stdbool.h>
#include <stddef.h>
#include "part_record.h"
#include "reference_design.h"

/* The check of one instance against its reference circuit. */

enum {
    CP_REF_MAX_BLOCKERS = 128,
    CP_REF_MAX_ITEM_NAME = CP_REQ_ID_CAP + CP_REQ_CONDITION_CAP
};

typedef enum {
    CP_REF_NOT_CHECKED = 0,
    CP_REF_PASS = 1,
    CP_REF_FAIL = 2
} CpRefState;

/* reason is empty for a pass. known is true when range has a value. */
typedef struct {
    CpRefState state;
    const char *reason;
    bool known;
    CpRefRange range;
} CpRefValue;

/* node is the port or net after the local edits. */
typedef struct {
    bool matched;
    bool edited;
    int node;
    unsigned unit;
    CpPinType type;
} CpRefPinResult;

/* The facts of one part record. The entry has the index of the pattern part. */
typedef struct {
    bool loaded;
    bool covered;
    char manufacturer[CP_PART_ID_CAP];
    char orderable_id[CP_PART_ID_CAP];
    char hash[32];
} CpRefPartResult;

/* blockers counts those of this instance. */
typedef struct {
    size_t blockers;
    CpRefValue values[CP_REF_MAX_ELEMENTS];
    CpRefPinResult pins[CP_REF_MAX_PINS];
    CpRefPartResult parts[CP_REF_MAX_ELEMENTS];
    CpRefValue links[CP_REF_MAX_LINKS];
} CpRefResult;

/* failed is false when information or a review is missing. instance is an
 * index, or CP_REF_NONE. */
typedef struct {
    int instance;
    bool failed;
    const char *code;
    const char *message;
    char item[CP_REF_MAX_ITEM_NAME];
} CpRefBlocker;

/* The counts include the blockers that items cannot store. */
typedef struct {
    CpRefBlocker items[CP_REF_MAX_BLOCKERS];
    size_t stored;
    size_t count;
    size_t failed;
} CpRefBlockers;

typedef struct {
    const CpRefPattern *pattern;
    const CpRefInstance *instance;
    const CpRefRequirements *requirements;
    CpRefResult *result;
    CpRefBlockers *blockers;
    int index;
} CpRefSubject;

void cp_ref_block(CpRefBlockers *blockers, const CpRefBlocker *blocker);
/* Return the statement of the instance for an element, or NULL. */
const CpRefInput *cp_ref_input_of(const CpRefInstance *instance, int element);
const CpRefPartUse *cp_ref_use_of(const CpRefInstance *instance, int element);
/* Return the parameter that covers one condition of a linked requirement. */
int cp_ref_cover_of(const CpRefInstance *instance, const CpRefLink *link,
                    const char *condition);
const CpRefConnection *cp_ref_connection_of(const CpRefInstance *instance,
                                            int element);
/* Write the net of the design, or instance/net for an internal net. */
bool cp_ref_net_name(const CpRefPattern *pattern, const CpRefInstance *instance,
                     int node, char *out, size_t cap);
const char *cp_ref_state_name(CpRefState state);

/* Prepare the pins of the instance. Call it before the other checks. */
void cp_ref_check_start(const CpRefSubject *subject);
/* Compare the exact pins of a part record with the pattern. */
void cp_ref_check_record(const CpRefSubject *subject, const CpRefPartUse *use,
                         const CpPartRecord *record,
                         const CpPartIssues *issues);
/* Check the review, the parts, the connections, the values and the limits. */
void cp_ref_check_instance(const CpRefSubject *subject);

#endif
