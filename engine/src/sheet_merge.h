#ifndef COPPERLINE_SHEET_MERGE_H
#define COPPERLINE_SHEET_MERGE_H

#include <stdbool.h>
#include <stddef.h>
#include "sexpr_walk.h"
#include "status.h"

/* Merge three revisions of one sheet file: the accepted baseline, the current
 * file of the person and the proposal. The result is the text of the current
 * file. Only the attributes that the proposal changes get other bytes. An
 * object is known by its UUID, and an embedded symbol definition by its name.
 *
 * The merge compares meaning and not bytes, because KiCad writes a file again
 * in another form: numbers by value, and a missing statement is equal to the
 * default that KiCad writes for it. */
enum {
    CP_MERGE_MAX_ITEMS = 4096,
    CP_MERGE_TEXT_CAP = 512,
    CP_MERGE_ID_CAP = 17,
    CP_MERGE_MAX_CHOICES = 256,
    CP_MERGE_MAX_OBJECTS = 65536,
    CP_MERGE_MAX_ATTRIBUTES = 262144,
    CP_MERGE_OBJECT_ATTRIBUTES = 8192
};

/* Which revision changed the attribute. */
typedef enum {
    CP_MERGE_CURRENT = 0,
    CP_MERGE_PROPOSED = 1,
    /* Both made the same change. */
    CP_MERGE_AGREED = 2,
    /* Both changed it in different ways. */
    CP_MERGE_CONFLICT = 3
} CpMergeSource;

typedef enum {
    /* Position, size, text style and place in the file. */
    CP_MERGE_GEOMETRY = 0,
    /* A note, a graphic or a title block. */
    CP_MERGE_NOTE = 1,
    /* The reference of an instance, or the name of a sheet. */
    CP_MERGE_REFERENCE = 2,
    /* A field that is not electrical, for example a data sheet. */
    CP_MERGE_FIELD = 3,
    /* Electrical or assembly statements. */
    CP_MERGE_VALUE = 4,
    CP_MERGE_FOOTPRINT = 5,
    CP_MERGE_PART_NUMBER = 6,
    CP_MERGE_FITTED = 7,
    /* In the bill of materials, on the board, in the simulation. */
    CP_MERGE_USE = 8,
    /* The library identifier, the unit or an alternate pin function. */
    CP_MERGE_SYMBOL = 9,
    CP_MERGE_DEFINITION = 10,
    /* Wires, junctions, labels, sheet pins and no-connect marks. The files do
     * not show if a connection changed. The netlist does. */
    CP_MERGE_WIRING = 11,
    /* A sheet and its file. */
    CP_MERGE_SHEET = 12,
    CP_MERGE_OTHER = 13,
    CP_MERGE_CLASS_COUNT = 14
} CpMergeClass;

/* What the revision of source did. For a conflict, it is what the person did. */
typedef enum {
    CP_MERGE_CHANGED = 0,
    CP_MERGE_ADDED = 1,
    CP_MERGE_REMOVED = 2
} CpMergeAction;

/* A decision of the caller about one item. */
typedef enum {
    CP_MERGE_UNDECIDED = 0,
    CP_MERGE_KEEP = 1,
    CP_MERGE_TAKE = 2
} CpMergeDecision;

/* One changed attribute, or one object that is only in some revisions. All
 * changed positions and text styles of one object with one source are one item,
 * and its attribute and texts are those of the first one. The
 * texts are the statements of the three revisions. A text that is too long
 * shows the part around its first difference, with "..." at each end that is
 * cut. id is a hash of the file, the object, the attribute and the complete
 * texts, so that a decision is valid only for exactly this difference. */
typedef struct {
    char id[CP_MERGE_ID_CAP];
    CpMergeSource source;
    CpMergeClass class_of;
    CpMergeAction action;
    CpMergeDecision decision;
    /* True when the proposal also changed this position. The position of the
     * person stays, and this is no conflict. source is then CURRENT. */
    bool position_kept;
    /* True for a symbol definition when the result does not follow the source
     * or the decision, because a symbol of the result needs the definition. */
    bool overruled;
    char file[CP_SHEET_FILE_CAP];
    char object[CP_WALK_WORD_CAP];
    char uuid[CP_UUID_CAP];
    char reference[CP_NAME_CAP];
    /* Empty for a complete object. */
    char attribute[CP_NAME_CAP];
    /* The path of the sheet for an attribute of one instance. */
    char instance[CP_INSTANCE_CAP];
    char baseline[CP_MERGE_TEXT_CAP];
    char current[CP_MERGE_TEXT_CAP];
    char proposed[CP_MERGE_TEXT_CAP];
} CpMergeItem;

typedef struct {
    char id[CP_MERGE_ID_CAP];
    CpMergeDecision decision;
    bool used;
} CpMergeChoice;

typedef struct {
    CpMergeChoice items[CP_MERGE_MAX_CHOICES];
    size_t count;
} CpMergeChoices;

typedef struct {
    CpMergeItem items[CP_MERGE_MAX_ITEMS];
    size_t count;
    /* Items that did not fit. The caller must then stop. */
    size_t omitted;
} CpMergeList;

typedef struct {
    const char *text;
    size_t length;
} CpMergeText;

/* Work storage. It is too large for the stack. */
typedef struct CpMergeWork CpMergeWork;
CpMergeWork *cp_merge_work(void);

const char *cp_merge_class_name(CpMergeClass class_of);
const char *cp_merge_source_name(CpMergeSource source);
/* True for a class that a person must decide when the person changed it. */
bool cp_merge_is_electrical(CpMergeClass class_of);
/* True when the item needs a decision: a conflict, or an electrical change of
 * the person. Wiring is decided from the netlist. */
bool cp_merge_needs_decision(const CpMergeItem *item);

/* Merge one file and append its items to list. An empty decision of an item
 * that needs one keeps the current statement in the result, and the item stays
 * undecided. KEEP and TAKE are valid for each item: KEEP gives the statement of
 * the current file, and TAKE that of the proposal. The caller resets the used
 * member of the choices before the first file, and refuses a choice that no
 * file used.
 *
 * An empty baseline means that both sides added the file. Then each difference
 * is a conflict. An absent current or proposed file is a matter of the caller.
 *
 * The result has the line ends of the current file. The function reads the
 * result again and compares it with the plan (merge_failed). Other reasons are
 * malformed_sheet, ambiguous_identity, other_sheet, other_format and
 * limit_exceeded. */
bool cp_sheet_merge(const char *file, const CpMergeText *baseline,
                    const CpMergeText *current, const CpMergeText *proposed,
                    CpMergeChoices *choices, CpMergeWork *work,
                    CpMergeList *list, char *out, size_t cap, size_t *length,
                    CpError *error);

#endif
