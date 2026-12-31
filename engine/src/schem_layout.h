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
    CP_LAYOUT_MAX_LABELS = 12288,
    CP_LAYOUT_MAX_SHEET_PINS = 4096,
    CP_LAYOUT_MAX_TEXTS = 8192,
    CP_LAYOUT_TEXT_CAP = 512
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

/* The place of one pin on the frame of a child sheet. item is the sheet, and
 * pin is the index for cp_layout_sheet_pin. angle is 180 for the left side and
 * 0 for the right side. */
typedef struct {
    size_t item;
    size_t pin;
    int64_t x;
    int64_t y;
    unsigned angle;
} CpLayoutSheetPin;

/* A text without a connection. The role and the key make its identifier, so
 * the pair is unique in a sheet, and it does not change with the position. */
typedef enum {
    CP_TEXT_TITLE = 0,
    CP_TEXT_PATH = 1,
    CP_TEXT_HEADING = 2,
    CP_TEXT_BLOCK = 3,
    CP_TEXT_INDEX = 4,
    CP_TEXT_NOTE = 5
} CpLayoutTextRole;

/* x and y are the left end of the upper edge. size is the height of a letter.
 * A line feed starts a new line below. */
typedef struct {
    CpLayoutTextRole role;
    char key[CP_NAME_CAP];
    char text[CP_LAYOUT_TEXT_CAP];
    int64_t x;
    int64_t y;
    int64_t size;
    bool bold;
} CpLayoutText;

/* The regions of the approved style. body has the circuit or the blocks, index
 * is the space at the right for the pin index, and notes is the space below.
 * title_block belongs to the drawing sheet of KiCad. */
typedef struct {
    CpSchemBox page;
    CpSchemBox heading;
    CpSchemBox body;
    CpSchemBox index;
    CpSchemBox notes;
    CpSchemBox title_block;
} CpLayoutFrame;

/* What needs space on each paper before a style places the circuit. design is
 * NULL for a layout without an index and notes. fits is the result for the
 * paper of the layout. */
typedef struct {
    const CpSchematic *design;
    size_t sheet;
    bool index;
    bool fits;
} CpLayoutSides;

typedef struct {
    const char *paper;
    int64_t paper_width;
    int64_t paper_height;
    CpLayoutFrame frame;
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
    CpLayoutSheetPin sheet_pins[CP_LAYOUT_MAX_SHEET_PINS];
    size_t sheet_pin_count;
    CpLayoutText texts[CP_LAYOUT_MAX_TEXTS];
    size_t text_count;
    CpLayoutSides sides;
    CpPinIndex pin_index;
} CpLayout;

/* Place one sheet in the style that the plan selects for it. */
bool cp_layout_sheet(const CpSchematic *design, size_t sheet, CpLayout *layout,
                     CpSchemError *error);
/* The local net of the sheet pin at position index of a child instance, or
 * CP_SCHEM_NONE after the last pin. port is the local net in the child. */
int cp_layout_sheet_pin(const CpSchematic *design, size_t instance,
                        size_t index, size_t *port);

#endif
