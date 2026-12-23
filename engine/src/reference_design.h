#ifndef COPPERLINE_REFERENCE_DESIGN_H
#define COPPERLINE_REFERENCE_DESIGN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "reference_pattern.h"
#include "requirements.h"

/* The instances of a design. Each instance has its own operating conditions,
 * parts and connections. It never changes the reference circuit. */

enum {
    CP_REF_MAX_INSTANCES = 8,
    CP_REF_MAX_EDITS = 16,
    CP_REF_MAX_LINKS = 16,
    CP_REF_NET_CAP = 48,
    CP_REF_MAX_POINTS = 2 * CP_REQ_MAX_CASES
};

/* The operating condition for one parameter. It comes from a requirement, from
 * one condition of a requirement, or from the stated source. element is the
 * parameter and requirement is an index, or CP_REF_NONE. */
typedef struct {
    int element;
    const CpRefUnit *unit;
    int64_t bounds[2];
    int requirement;
    char condition[CP_REQ_CONDITION_CAP];
    char source[CP_REF_TEXT_CAP];
    size_t position;
    uint64_t digest;
} CpRefInput;

typedef struct {
    int element;
    bool fitted;
    char reason[CP_REF_TEXT_CAP];
    char record[CP_REF_FILE_CAP];
    bool has_value;
    const CpRefUnit *unit;
    int64_t value;
    int64_t tolerance;
    size_t position;
    uint64_t digest;
} CpRefPartUse;

typedef struct {
    int element;
    char net[CP_REF_NET_CAP];
    uint64_t digest;
} CpRefConnection;

/* A local change of one pin. node is a port or a net of the pattern, or
 * CP_REF_NONE for an open pin. */
typedef struct {
    int element;
    size_t pin;
    int node;
    char reason[CP_REF_TEXT_CAP];
    uint64_t digest;
} CpRefEdit;

/* One condition of a requirement that a parameter covers, although the
 * parameter cites another origin. */
typedef struct {
    char condition[CP_REQ_CONDITION_CAP];
    int element;
} CpRefCover;

/* A requirement that the instance must meet. calculation is the result to
 * compare, or CP_REF_NONE. checks holds verification elements. */
typedef struct {
    int requirement;
    int calculation;
    CpRefCover covers[CP_REF_MAX_PARAMETERS];
    size_t cover_count;
    CpRefSet checks;
    size_t position;
    uint64_t digest;
} CpRefLink;

typedef struct {
    char id[CP_REF_ID_CAP];
    size_t pattern;
    CpRefInput inputs[CP_REF_MAX_PARAMETERS];
    size_t input_count;
    CpRefPartUse parts[CP_REF_MAX_PARTS];
    size_t part_count;
    CpRefConnection connections[CP_REF_MAX_PORTS];
    size_t connection_count;
    CpRefEdit edits[CP_REF_MAX_EDITS];
    size_t edit_count;
    CpRefLink links[CP_REF_MAX_LINKS];
    size_t link_count;
} CpRefInstance;

/* digests has one digest for each requirement. It also covers the resolutions
 * of the requirement. */
typedef struct {
    char file[CP_REF_FILE_CAP];
    CpRequirementsDocument document;
    uint64_t digests[CP_REQ_MAX_REQUIREMENTS];
} CpRefRequirements;

typedef struct {
    char id[CP_REF_NAME_CAP];
    char requirements[CP_REF_FILE_CAP];
    CpRefInstance instances[CP_REF_MAX_INSTANCES];
    size_t instance_count;
} CpRefDesign;

/* The content that the names in an instance refer to. */
typedef struct {
    const CpRefPattern *patterns;
    const CpRefRequirements *requirements;
} CpRefContext;

/* The numbers that an operating condition must cover: the bounds of the
 * requirement, or of one condition in each of its cases. complete is false
 * when a case does not state the condition. */
typedef struct {
    CpQuantity items[CP_REF_MAX_POINTS];
    size_t count;
    bool complete;
} CpRefPoints;

void cp_ref_requirement_points(const CpRequirement *requirement,
                               const char *condition, CpRefPoints *points);
/* Read the members that do not need another file. */
bool cp_ref_design_head(const CpRefReader *reader, CpRefDesign *design);
/* Read the circuit file name of one instance. */
bool cp_ref_design_circuit(const CpRefReader *reader, size_t index,
                           char out[CP_REF_FILE_CAP]);
/* Load the requirements text. The reader has the parsed form of the text. */
bool cp_ref_requirements_read(const CpRefReader *reader, const char *text,
                              size_t len, CpRefRequirements *requirements);
/* Read one instance. Its pattern is loaded. */
bool cp_ref_instance_read(const CpRefReader *reader, size_t index,
                          const CpRefContext *context, CpRefInstance *instance);

#endif
