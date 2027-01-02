#ifndef COPPERLINE_ROUTE_RECORD_H
#define COPPERLINE_ROUTE_RECORD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_object.h"
#include "board_types.h"
#include "cp_limits.h"
#include "route.h"
#include "sha256.h"
#include "sink.h"

/* The record of the tracks and vias that the local router made: the file
 * "<board>.routes.json" beside the board "<board>.kicad_pcb".
 *
 *     cp_route_record_load(&place, &memory, &record)    read the file
 *     cp_route_own_find(...)                            route_own.h: what is still its own
 *     cp_route_record_write(&record, &sink)             the text of the new file
 *
 * The record alone never makes a track own. route_own.h compares it with the board. When the
 * file cannot be used, the record is empty and state has the reason. */

#define CP_ROUTE_RECORD_SCHEMA "copperline.board-routes.v1"
/* The version of the router that writes the record. Change it when a new router must not move
 * the tracks of the old one. */
#define CP_ROUTE_RECORD_ROUTER "1"

enum {
    CP_ROUTE_RECORD_MAX_BYTES = CP_MAX_TREE_FILE_BYTES,
    CP_ROUTE_RECORD_MAX_ROUTES = 4096,
    CP_ROUTE_RECORD_MAX_OBJECTS = 65536,
    CP_ROUTE_RECORD_MAX_NAMES = 65536
};

typedef enum {
    /* Nobody looked for a record. */
    CP_ROUTE_RECORD_NOT_READ = 0,
    CP_ROUTE_RECORD_GOOD = 1,
    /* There is no file. */
    CP_ROUTE_RECORD_NONE = 2,
    /* The file cannot be read, or it is a link. */
    CP_ROUTE_RECORD_UNREADABLE = 3,
    /* The file has another schema, or none. */
    CP_ROUTE_RECORD_OTHER_SCHEMA = 4,
    /* Another version of the router wrote it. */
    CP_ROUTE_RECORD_OTHER_ROUTER = 5,
    /* It is for a board with another name. */
    CP_ROUTE_RECORD_OTHER_BOARD = 6,
    /* It is not JSON, or a member is unknown, missing, doubled or wrong. */
    CP_ROUTE_RECORD_INVALID = 7,
    /* It is above a limit, or the memory is too small. */
    CP_ROUTE_RECORD_LIMIT = 8
} CpRouteRecordState;

/* A track, or a via with both points equal. size is the width of a track or the diameter of a
 * via. drill is 0 for a track. layer is empty for a via. */
typedef struct {
    char uuid[CP_OBJECT_UUID_CAP];
    CpBoardPoint points[2];
    int32_t size;
    int32_t drill;
    const char *layer;
} CpRouteRecordObject;

/* One request and the copper that it made. The names are entries of CpRouteRecord.names: a pad
 * is its footprint, a point and its number, for example "U3.7". No pads are all copper of the
 * net, and no layers are all layers. The other values are those of CpRouteBoardNet. */
typedef struct {
    const char *net;
    uint32_t first_pad;
    uint32_t pad_count;
    uint32_t first_layer;
    uint32_t layer_count;
    int32_t width;
    int32_t min_width;
    bool no_vias;
    bool via_in_pad;
    /* The tracks, and then the vias. */
    uint32_t first_object;
    uint32_t object_count;
} CpRouteRecordRoute;

typedef struct {
    CpRouteRecordState state;
    /* The name of the board file. */
    const char *board;
    CpRouteRecordRoute *routes;
    uint32_t route_count;
    uint32_t route_capacity;
    CpRouteRecordObject *objects;
    uint32_t object_count;
    uint32_t object_capacity;
    const char **names;
    uint32_t name_count;
    uint32_t name_capacity;
    /* The texts, each with its null byte. */
    char *text;
    size_t text_used;
    size_t text_capacity;
} CpRouteRecord;

/* The name of the record for a board file. False for a name that does not end with
 * ".kicad_pcb", or that is too long. */
bool cp_route_record_name(const char *board, char out[CP_SHEET_FILE_CAP]);

/* Give the record its arrays for a text of this length, or for all limits with length 0. The
 * memory must be aligned for a uint64_t. False when it is too small. The record is empty. */
bool cp_route_record_init(CpRouteRecord *record, size_t length, const CpRouteMemory *memory);

/* Copy a text into the record. Return NULL when there is no space. */
const char *cp_route_record_text(CpRouteRecord *record, const char *text);

/* Read a complete record. board is the name of the board file, for example "panel.kicad_pcb".
 * memory needs 6 times the length of the text and 1,024 bytes. The largest file needs about 23 MiB.
 * After each state except CP_ROUTE_RECORD_GOOD, the record has no route. The state is also in the
 * record. */
CpRouteRecordState cp_route_record_parse(CpRouteRecord *record, const char *text, size_t length,
                                         const char *board, const CpRouteMemory *memory);

/* The board in the canonical project directory. board can have directories in front of its name. buffer is
 * for the text of the file. */
typedef struct {
    const char *directory;
    const char *board;
    char *buffer;
    size_t capacity;
} CpRouteRecordPlace;

/* Read the record beside a board. hash gets the digest of the file, or an empty text when there is
 * no file or when it cannot be read. */
CpRouteRecordState cp_route_record_load(CpRouteRecord *record, const CpRouteRecordPlace *place,
                                        const CpRouteMemory *memory, char hash[CP_SHA256_CAP]);

/* Can a new record replace this file? Only when there is none, or when it is good. Each other file
 * stays: it can be that of a newer program. */
bool cp_route_record_can_replace(CpRouteRecordState state);

/* The reason for a person, for example "no_record". */
const char *cp_route_record_reason(CpRouteRecordState state);

/* Write the record. The same record gives the same bytes. False when a value has no place in the
 * file, or when the sink failed. */
bool cp_route_record_write(const CpRouteRecord *record, CpSink *sink);

#endif
