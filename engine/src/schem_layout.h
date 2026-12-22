#ifndef COPPERLINE_SCHEM_LAYOUT_H
#define COPPERLINE_SCHEM_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "schem.h"

/* The positions of one sheet file. This is the only module that selects
 * positions, so another module can replace it. The writer and the comparison
 * do not depend on the method. x points right and y points down. */
enum {
    CP_LAYOUT_MAX_ITEMS = 4096,
    CP_LAYOUT_MAX_WIRES = 24576,
    CP_LAYOUT_MAX_LABELS = 12288
};

typedef enum {
    CP_ITEM_UNIT = 0,
    CP_ITEM_SHEET = 1,
    CP_ITEM_FLAG = 2,
    CP_ITEM_PORT = 3
} CpItemKind;

/* index is a component, an instance or a local net. A flag and a port belong
 * to a local net. text is the place of the first field. */
typedef struct {
    CpItemKind kind;
    size_t index;
    unsigned unit;
    int64_t x;
    int64_t y;
    int64_t width;
    int64_t height;
    int64_t text_x;
    int64_t text_y;
} CpLayoutItem;

/* item, pin and part identify the element for its stable identifier. pin is
 * an index of the pins of the item, and part counts the elements of one pin. */
typedef struct {
    size_t item;
    size_t pin;
    unsigned part;
} CpLayoutOwner;

typedef struct {
    CpLayoutOwner owner;
    int64_t x1;
    int64_t y1;
    int64_t x2;
    int64_t y2;
} CpLayoutWire;

typedef struct {
    CpLayoutOwner owner;
    int64_t x;
    int64_t y;
} CpLayoutPoint;

/* net is a local net. angle is the direction of the text. */
typedef struct {
    CpLayoutOwner owner;
    size_t net;
    int64_t x;
    int64_t y;
    unsigned angle;
    bool port;
} CpLayoutLabel;

typedef struct {
    const char *paper;
    int64_t paper_width;
    int64_t paper_height;
    CpLayoutItem items[CP_LAYOUT_MAX_ITEMS];
    size_t item_count;
    CpLayoutWire wires[CP_LAYOUT_MAX_WIRES];
    size_t wire_count;
    CpLayoutPoint junctions[CP_LAYOUT_MAX_WIRES];
    size_t junction_count;
    CpLayoutPoint no_connects[CP_LAYOUT_MAX_LABELS];
    size_t no_connect_count;
    CpLayoutLabel labels[CP_LAYOUT_MAX_LABELS];
    size_t label_count;
} CpLayout;

/* Place one sheet. */
bool cp_layout_sheet(const CpSchematic *design, size_t sheet, CpLayout *layout,
                     CpSchemError *error);
/* The local net of the sheet pin at position index of a child instance, or
 * CP_SCHEM_NONE after the last pin. port is the local net in the child. */
int cp_layout_sheet_pin(const CpSchematic *design, size_t instance,
                        size_t index, size_t *port);

#endif
