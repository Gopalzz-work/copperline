#ifndef COPPERLINE_BOARD_BATCH_H
#define COPPERLINE_BOARD_BATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board.h"
#include "board_copy.h"
#include "board_object.h"
#include "board_workspace.h"
#include "sha256.h"
#include "status.h"

/* A batch of exact edits of one open board.
 *
 *     cp_board_batch_plan(batch, &request, &error)    a preview: nothing changes
 *     cp_board_batch_apply(batch, workspace, &error)  every edit or none
 *     cp_board_batch_undo(batch, workspace, &error)   the bytes from before
 *
 * The edits run in their order, and a later edit sees the result of an earlier
 * one. All bytes outside the listed changes stay the same. The batch keeps the
 * new and old bytes in the memory of the caller. It writes no file. */

typedef enum {
    /* Move by point, or with absolute to point. The position of an object is
     * its "at", or its first point. A part of a footprint needs an "at" for
     * absolute. */
    CP_EDIT_MOVE = 0,
    /* Turn counterclockwise by angle, at most one turn. With absolute: turn a
     * footprint or text to this angle. The center is the position of the object
     * unless has_center. */
    CP_EDIT_ROTATE,
    /* Mirror from left to right through the center, to the other side. */
    CP_EDIT_FLIP,
    CP_EDIT_LOCK,
    CP_EDIT_UNLOCK,
    CP_EDIT_DELETE,
    /* text is the new text of a text or field. */
    CP_EDIT_SET_TEXT,
    CP_EDIT_HIDE,
    CP_EDIT_SHOW,
    /* text is a layer name. */
    CP_EDIT_SET_LAYER,
    /* text is a net name, or empty for no net. */
    CP_EDIT_SET_NET,
    /* width of a track or of the line of a graphic. */
    CP_EDIT_SET_WIDTH,
    /* width is the diameter and drill the hole of a via. */
    CP_EDIT_SET_VIA,
    /* points replaces the points of a line, arc, graphic or zone outline. */
    CP_EDIT_SET_POINTS,
    /* A new track, via, zone, graphic or text from create. */
    CP_EDIT_CREATE,
    /* library is the text of a .kicad_mod file and text its library name. */
    CP_EDIT_REPLACE_FOOTPRINT,
    /* limit gets the value width. uuid is not used. */
    CP_EDIT_SET_LIMIT,
    CP_EDIT_COUNT
} CpBoardEditKind;

/* One edit. uuid names an object of the board, or a text or graphic in a
 * footprint. For a new object it can be NULL: the batch then makes one. */
typedef struct {
    CpBoardEditKind kind;
    const char *uuid;
    bool absolute;
    bool has_center;
    CpBoardPoint point;
    CpBoardPoint center;
    int64_t angle;
    const char *text;
    int32_t width;
    int32_t drill;
    const CpBoardPoint *points;
    size_t point_count;
    CpBoardLimit limit;
    const CpObjectSpec *create;
    CpObjectText library;
} CpBoardOp;

enum {
    CP_BATCH_MAX_EDITS = 16384,
    /* A key for each object and net name that the edits use, for the footprint of
     * a text or graphic, and for the groups of the board. */
    CP_BATCH_MAX_KEYS = 4 * CP_BATCH_MAX_EDITS,
    CP_BATCH_SLOTS = 4 * CP_BATCH_MAX_EDITS
};

typedef enum {
    CP_BATCH_CHANGED = 0,
    CP_BATCH_CREATED = 1,
    CP_BATCH_DELETED = 2
} CpBatchAction;

/* One top-level object of the board that the batch changes. old_start and
 * old_len are bytes of the board before the batch, new_start is the position
 * after it. type is the name of its list. */
typedef struct {
    CpBatchAction action;
    CpObjectName type;
    char uuid[CP_OBJECT_UUID_CAP];
    size_t old_start;
    size_t old_len;
    size_t new_start;
    size_t new_len;
    /* Positions of the bytes in the memory of the batch. */
    size_t old_text;
    size_t new_text;
    /* The number of the first edit of the object, and of the last one. A group
     * that lost members has the number of the last deletion. */
    size_t edit;
    size_t last;
} CpBatchPatch;

/* A text that the plan searches in the board: a UUID or a net name in quotes.
 * start is the position of the top-level object that contains a UUID. patch is
 * the number of the change that makes a new object, from 1. group is the number
 * of the key of the group that contains the object, from 1. */
typedef struct {
    uint64_t hash;
    CpObjectText value;
    bool net;
    size_t matches;
    size_t start;
    size_t patch;
    size_t group;
    /* For a group: free tells that the group was read and has no lock now.
     * changed and gone tell that some or all members were deleted, and edit is
     * the number of the last such edit. */
    bool free;
    bool changed;
    bool gone;
    size_t edit;
} CpBatchKey;

typedef enum {
    CP_BATCH_EMPTY = 0,
    CP_BATCH_PLANNED = 1,
    CP_BATCH_APPLIED = 2
} CpBatchState;

typedef struct {
    const CpBoardWorkspace *board;
    /* The hash of the board that the caller has seen. The plan refuses another
     * board with the reason board_changed. */
    uint64_t base;
    /* The facts of the board from cp_board_read. */
    const CpBoardInfo *info;
    const CpBoardOp *edits;
    size_t edit_count;
    /* The text of the .kicad_pro file. It is only for limits of the project,
     * and data can be NULL without them. */
    CpObjectText project;
} CpBatchRequest;

/* The result of a plan. memory has space for the new text of each edit and for
 * the old text of the changed objects. The structure is large: give it static
 * storage. */
typedef struct {
    CpBatchState state;
    uint64_t base;
    uint64_t result;
    size_t base_len;
    size_t result_len;
    /* The changes in the order of the file. */
    CpBatchPatch patches[CP_BATCH_MAX_EDITS];
    CpBoardChange changes[CP_BATCH_MAX_EDITS];
    size_t count;
    /* The new project text in memory, or a length of 0 without a change. */
    size_t project_start;
    size_t project_len;
    /* The hash of the project text that the plan got, or an empty text. */
    char project_base[CP_SHA256_CAP];
    /* Zones on the board have copper that no longer fits the other objects.
     * Fill all zones before a check or an export. */
    bool refill_needed;
    /* The number of the edit that caused a refusal, or SIZE_MAX. */
    size_t failed_edit;
    /* The object that prevents the edit, for example a locked group. */
    char conflict[CP_NAME_CAP];
    CpText memory;
    CpObjectLayers layers;
    CpBatchKey keys[CP_BATCH_MAX_KEYS];
    size_t key_count;
    /* The number of the change for the position of an object, from 1. */
    uint32_t slots[CP_BATCH_SLOTS];
    CpObjectPads pads;
} CpBoardBatch;

void cp_board_batch_init(CpBoardBatch *batch, char *memory, size_t size);

/* Calculate every edit without a change of the board. Return false and name
 * the edit in failed_edit when one edit is not possible. */
bool cp_board_batch_plan(CpBoardBatch *batch, const CpBatchRequest *request,
                         CpError *error);

/* Apply a planned batch. The board must still have the base revision. The
 * result is read again with the grammar of KiCad. If it is not valid, the old
 * bytes return and the batch stays planned. After a failure, after has no valid
 * facts: read the board again. */
bool cp_board_batch_apply(CpBoardBatch *batch, CpBoardWorkspace *workspace,
                          CpBoardInfo *after, CpError *error);

/* Return to the exact bytes from before the batch. The board must have the
 * revision that the batch made. */
bool cp_board_batch_undo(CpBoardBatch *batch, CpBoardWorkspace *workspace,
                         CpError *error);

/* The bytes from the first to the last change, for the index of the board.
 * After an undo, exchange old_len and new_len. */
CpBoardChange cp_board_batch_range(const CpBoardBatch *batch);

/* The objects of a board as hashes, to explain what changed between a preview
 * and its confirmation. */
enum {
    CP_DIGEST_MAX_OBJECTS = 65536,
    CP_DIGEST_MAX_LISTED = 32
};

/* identity is the UUID. The objects without a UUID, for example the setup
 * and teardrops, have one identity for each name. content is the hash of the
 * tokens of the object, without the space and the comments. The order of the parts
 * of a footprint that KiCad sorts does not change it, except for fields with one
 * name and groups with one object. */
typedef struct {
    uint64_t identity[2];
    uint64_t content;
    CpObjectName type;
    bool has_uuid;
} CpDigestItem;

/* items are in the order of their identity. total counts all objects. The
 * digest is complete when total is equal to count. A larger board has the objects
 * with the smallest identities in its digest. */
typedef struct {
    uint64_t board;
    CpDigestItem items[CP_DIGEST_MAX_OBJECTS];
    size_t count;
    size_t total;
} CpBoardDigest;

typedef struct {
    CpBatchAction action;
    CpObjectName type;
    char uuid[CP_OBJECT_UUID_CAP];
} CpDigestChange;

/* The difference of two boards. An object without a UUID has an empty uuid. */
typedef struct {
    CpDigestChange items[CP_DIGEST_MAX_LISTED];
    size_t listed;
    size_t created;
    size_t changed;
    size_t deleted;
    /* False when a board has more objects than the digest can hold. The changes
     * are correct then, but there can be more. */
    bool complete;
    /* The boards differ only in the order of objects or of the parts of a footprint,
     * the space between tokens, comments or the line endings. The order of two objects
     * or parts of a footprint with one UUID is also in this, and that of two groups of
     * the board with one object and of two properties of the board with one name. KiCad
     * writes only the first of these. */
    bool only_layout;
} CpBoardDifference;

/* The board must be a text that cp_board_read accepted. */
void cp_board_digest(CpBoardDigest *digest, const CpBoardWorkspace *board);
/* Compare the digest of a preview with the digest of the board now. */
void cp_board_digest_compare(const CpBoardDigest *before, const CpBoardDigest *now,
                             CpBoardDifference *difference);

/* One object that a batch changed. item has the content after the batch, or
 * the old content of a deleted object. before is the object before the batch, and
 * a created object has none. at is work storage. */
typedef struct {
    CpBatchAction action;
    CpDigestItem item;
    CpDigestItem before;
    size_t at;
} CpDigestUndo;

/* Make the digest of the board before a batch from the digest after it. base is
 * the revision before the batch. Return false when the digest does not have an
 * object of the list. The digest is then not valid. */
bool cp_board_digest_undo(CpBoardDigest *digest, CpDigestUndo *changes, size_t count,
                          uint64_t base);

#endif
