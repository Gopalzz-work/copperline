#ifndef COPPERLINE_RELAYOUT_MAP_H
#define COPPERLINE_RELAYOUT_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "schem.h"

/* The places of the elements of one sheet and the bytes of each coordinate. A
 * layout change replaces these bytes only. The electrical reader does not keep
 * the bytes, so this is a second reader for the same file. */
enum {
    CP_MOVE_MAX_ELEMENTS = 16384,
    CP_MOVE_MAX_SPOTS = 65536,
    CP_MOVE_MAX_TEXTS = 16384,
    CP_MOVE_MAX_DEFINITIONS = 1024,
    CP_MOVE_TEXT_CAP = 4096
};

typedef enum {
    CP_MOVE_SYMBOL = 0,
    CP_MOVE_SHEET = 1,
    CP_MOVE_WIRE = 2,
    CP_MOVE_LABEL = 3,
    CP_MOVE_JUNCTION = 4,
    CP_MOVE_NO_CONNECT = 5,
    CP_MOVE_TEXT = 6
} CpMoveKind;

typedef struct {
    int64_t x;
    int64_t y;
} CpMovePoint;

/* order is the index of the element in the electrical reader: a symbol, a
 * child sheet, a wire or a point of the file. For a child sheet, point is its
 * first pin. Only a wire uses the second place. places counts the places of the
 * element itself, without its fields and pins. shift is the result. */
typedef struct {
    CpMoveKind kind;
    size_t order;
    size_t point;
    size_t point_count;
    CpMovePoint at[2];
    CpMovePoint shift[2];
    CpMovePoint size;
    unsigned places;
    char uuid[CP_UUID_CAP];
} CpMoveElement;

/* One pair of numbers in the text. end is 1 for the second end of a wire. */
typedef struct {
    size_t x_start;
    size_t x_length;
    size_t y_start;
    size_t y_length;
    CpMovePoint at;
    size_t element;
    unsigned end;
} CpMoveSpot;

typedef enum {
    CP_MOVE_FIELD = 0,
    CP_MOVE_REFERENCE = 1,
    CP_MOVE_NET_LABEL = 2,
    CP_MOVE_PORT = 3,
    CP_MOVE_GLOBAL = 4,
    CP_MOVE_NOTE = 5
} CpMoveTextKind;

/* A visible text. horizontal is -1 when the text starts at its place, 0 when
 * the place is its middle and 1 when it ends there. vertical is -1 when the
 * upper edge is at the place. */
typedef struct {
    CpMoveTextKind kind;
    size_t element;
    size_t columns;
    size_t lines;
    CpMovePoint at;
    unsigned angle;
    int64_t size;
    int horizontal;
    int vertical;
} CpMoveText;

/* A box with right below left has no area. */
typedef struct {
    CpSchemBox units[CP_CIRCUIT_MAX_UNITS + 1];
} CpMoveBodies;

typedef struct {
    CpMoveElement elements[CP_MOVE_MAX_ELEMENTS];
    size_t element_count;
    CpMoveSpot spots[CP_MOVE_MAX_SPOTS];
    size_t spot_count;
    CpMoveText texts[CP_MOVE_MAX_TEXTS];
    size_t text_count;
    CpMoveBodies bodies[CP_MOVE_MAX_DEFINITIONS];
    size_t definition_count;
    size_t symbol_count;
    size_t sheet_count;
    size_t wire_count;
    size_t point_count;
    char paper[16];
    CpSchemPart part;
    char text[CP_MOVE_TEXT_CAP];
} CpMoveMap;

/* Read the places of one sheet. An element that the electrical reader does not
 * know, such as an image or a line, is a refusal, because it could have to move
 * with a block. */
bool cp_move_map_read(CpMoveMap *map, const char *text, size_t length,
                      const char *file, CpSchemError *error);
/* A refusal of a layout change. It keeps the first one. */
bool cp_move_refuse(CpSchemError *error, const char *reason,
                    const char *subject, const char *message);

#endif
