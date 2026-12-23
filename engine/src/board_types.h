#ifndef COPPERLINE_BOARD_TYPES_H
#define COPPERLINE_BOARD_TYPES_H

#include <stdbool.h>
#include <stdint.h>

/* Shared types of the board engine. All coordinates and lengths are whole
 * nanometres in the coordinates of the board: x to the right, y down. All
 * angles are in degrees, counterclockwise on the screen, from 0 to less than
 * 360. A position in a footprint is already rotated and moved to the board. */

enum {
    CP_BOARD_MAX_LAYERS = 128,
    CP_BOARD_NO_LAYER = 255
};

/* "No record", for each index that can be absent: no net, no footprint. */
#define CP_BOARD_NONE UINT32_MAX

typedef struct {
    int32_t x;
    int32_t y;
} CpBoardPoint;

/* A box with both corners inside. An empty box has min.x > max.x. */
typedef struct {
    CpBoardPoint min;
    CpBoardPoint max;
} CpBoardBox;

/* A layer is its row in the layer table of the board. The copper layers come
 * first, from the top (row 0) to the bottom (row copper_count - 1). It is not
 * the layer number in the file. CP_BOARD_NO_LAYER is a layer that the table
 * does not have. */
typedef uint8_t CpBoardLayer;

/* One bit for each row of the layer table. */
typedef struct {
    uint64_t bits[2];
} CpBoardLayerSet;

/* A text in the board file, without its quotes. It can contain escapes and it
 * has no terminating null byte. Use the cp_board_text_* functions to read it.
 * len is 0 for a missing or empty text. */
typedef struct {
    uint32_t start;
    uint32_t len;
} CpBoardText;

/* The kinds of records in the index. */
typedef enum {
    CP_BOARD_KIND_NONE = 0,
    CP_BOARD_KIND_FOOTPRINT = 1,
    CP_BOARD_KIND_PAD = 2,
    CP_BOARD_KIND_TRACK = 3,
    CP_BOARD_KIND_VIA = 4,
    CP_BOARD_KIND_ZONE = 5,
    CP_BOARD_KIND_SHAPE = 6,
    CP_BOARD_KIND_LABEL = 7,
    CP_BOARD_KIND_OTHER = 8
} CpBoardKind;

/* One object: a record in the array of its kind. A reference is valid until
 * the next update or rebuild of the index. Keep the UUID to find an object
 * again after an edit. */
typedef struct {
    CpBoardKind kind;
    uint32_t index;
} CpBoardRef;

/* The bytes of one object in the board file, with its parentheses, and its
 * UUID. */
typedef struct {
    uint32_t start;
    uint32_t end;
    CpBoardText uuid;
} CpBoardSource;

#endif
