#ifndef COPPERLINE_REFERENCE_PATTERN_H
#define COPPERLINE_REFERENCE_PATTERN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "part_record.h"
#include "reference_json.h"

/* One reference circuit: a pattern with limits, evidence and tests. It has no
 * value of a design. Keep docs/reference-circuits.md in step. */

enum {
    CP_REF_ID_CAP = 24,
    CP_REF_NAME_CAP = 48,
    CP_REF_TITLE_CAP = 128,
    CP_REF_TEXT_CAP = 256,
    CP_REF_WORD_CAP = 16,
    CP_REF_MAX_SOURCES = 8,
    CP_REF_MAX_PORTS = 12,
    CP_REF_MAX_NETS = 24,
    CP_REF_MAX_PARTS = 24,
    CP_REF_MAX_PARAMETERS = 16,
    CP_REF_MAX_CONSTANTS = 16,
    CP_REF_MAX_CALCULATIONS = 32,
    CP_REF_MAX_LIMITS = 32,
    CP_REF_MAX_PLACEMENT = 16,
    CP_REF_MAX_CHECKS = 16,
    CP_REF_MAX_ELEMENTS = 188,
    CP_REF_MAX_PINS = 128,
    CP_REF_MAX_PART_PINS = 64,
    CP_REF_MAX_ALLOWED = 64,
    CP_REF_NONE = -1
};

/* The order of the kinds is the order of the elements. An element refers only
 * to earlier elements, so a calculation cannot depend on itself. */
typedef enum {
    CP_REF_PORT = 0,
    CP_REF_NET = 1,
    CP_REF_PART = 2,
    CP_REF_PARAMETER = 3,
    CP_REF_CONSTANT = 4,
    CP_REF_CALCULATION = 5,
    CP_REF_LIMIT = 6,
    CP_REF_PLACEMENT = 7,
    CP_REF_CHECK = 8,
    CP_REF_KIND_COUNT = 9
} CpRefKind;

typedef struct {
    char id[CP_REF_ID_CAP];
    char title[CP_REF_TITLE_CAP];
    char revision[CP_REF_TITLE_CAP];
    char locator[CP_REF_TEXT_CAP];
    char sha256[CP_PART_HASH_CAP];
    uint64_t digest;
} CpRefSource;

/* node is a port or a net, or CP_REF_NONE for a pin that stays open. */
typedef struct {
    char number[CP_PART_NUMBER_CAP];
    char function[CP_PART_NAME_CAP];
    int node;
} CpRefPin;

/* A list of texts in the names of the pattern. */
typedef struct {
    size_t first;
    size_t count;
} CpRefNames;

/* a and b are elements: the operands of a calculation, or in a the value of a
 * limit. first and count select pins of a part. manufacturer and orderable name
 * the exact parts of the evidence, and symbols the generic symbols that a part
 * can have. needs holds the elements that this element refers to. */
typedef struct {
    CpRefKind kind;
    char id[CP_REF_ID_CAP];
    char meaning[CP_REF_TEXT_CAP];
    char place[CP_REF_TITLE_CAP];
    int source;
    const CpRefUnit *unit;
    bool has_min;
    bool has_max;
    int64_t bounds[2];
    CpRefOp op;
    int a;
    int b;
    bool mandatory;
    size_t first;
    size_t count;
    char manufacturer[CP_PART_ID_CAP];
    CpRefNames orderable;
    CpRefNames symbols;
    char method[CP_REF_WORD_CAP];
    char stage[CP_REF_WORD_CAP];
    CpRefSet needs;
    uint64_t digest;
} CpRefElement;

typedef struct {
    bool stated;
    char reviewer[CP_REF_TITLE_CAP];
    char date[CP_REF_WORD_CAP];
    char statement[CP_REF_TEXT_CAP];
    char digest[32];
} CpRefReview;

/* digest covers each member except review. head_digest covers the members that
 * are not elements. */
typedef struct {
    char file[CP_REF_FILE_CAP];
    char id[CP_REF_NAME_CAP];
    char title[CP_REF_TITLE_CAP];
    char revision[CP_REF_TITLE_CAP];
    char function[CP_REF_TEXT_CAP];
    CpRefSource sources[CP_REF_MAX_SOURCES];
    size_t source_count;
    CpRefElement elements[CP_REF_MAX_ELEMENTS];
    size_t element_count;
    CpRefPin pins[CP_REF_MAX_PINS];
    size_t pin_count;
    char names[CP_REF_MAX_ALLOWED][CP_PART_ID_CAP];
    size_t name_count;
    CpRefReview review;
    char digest[32];
    uint64_t head_digest;
} CpRefPattern;

const char *cp_ref_circuit_schema(void);

/* The word for a kind in reports and review files, for example parameter. */
const char *cp_ref_kind_name(CpRefKind kind);
/* Return the element, or CP_REF_NONE. */
int cp_ref_find(const CpRefPattern *pattern, const char *id);
/* Read a pattern from a parsed document. */
bool cp_ref_pattern_read(const CpRefReader *reader, CpRefPattern *pattern);
/* unreviewed, current or stale. */
const char *cp_ref_review_status(const CpRefPattern *pattern);

#endif
