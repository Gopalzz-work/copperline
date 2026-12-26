#ifndef COPPERLINE_DRAWINGS_MAP_H
#define COPPERLINE_DRAWINGS_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "schem.h"
#include "symbol_pins.h"

/* What a person sees on one sheet: the place of each object, the area of each
 * visible text and the connection point of each pin. The sheet reader of the
 * generator refuses what it does not write. This reader takes each KiCad 10
 * sheet, also with turned symbols, because a review must work on the sheets of
 * a person. Lengths are in nanometres. x points right and y points down. */
enum {
    CP_RV_MAX_ITEMS = 16384,
    CP_RV_MAX_TEXTS = 16384,
    CP_RV_MAX_PINS = 32768,
    CP_RV_MAX_USES = 16384,
    CP_RV_MAX_DEFINITIONS = 2048,
    CP_RV_MAX_DEFINITION_PINS = 65536,
    CP_RV_MAX_ALTERNATES = 16384,
    CP_RV_STORE_BYTES = 8388608,
    CP_RV_TEXT_CAP = 4096,
    CP_RV_GRID = 1270000
};

typedef enum {
    CP_RV_SYMBOL = 0,
    CP_RV_SHEET = 1,
    CP_RV_SHEET_PIN = 2,
    CP_RV_WIRE = 3,
    CP_RV_BUS = 4,
    CP_RV_BUS_ENTRY = 5,
    CP_RV_JUNCTION = 6,
    CP_RV_NO_CONNECT = 7,
    CP_RV_LABEL = 8,
    CP_RV_GLOBAL = 9,
    CP_RV_PORT = 10,
    CP_RV_DIRECTIVE = 11,
    CP_RV_TEXT = 12,
    CP_RV_IMAGE = 13,
    CP_RV_GRAPHIC = 14
} CpRvKind;

/* An offset in the text store. 0 is the empty text. */
typedef size_t CpRvWord;

/* name is the reference of a symbol, the name of a sheet, the text of a label
 * or the text of a note. file is the file of a child sheet or the library
 * identifier of a symbol, and link is the target of a hyperlink. x2 and y2 are
 * the other end of a wire or a bus entry, or the opposite corner of a sheet.
 * box is the body. Its right side is left of its left side when there is none.
 * graphic says that the two corners are the area of a drawn shape.
 * parent is the sheet of a sheet pin. */
typedef struct {
    CpRvKind kind;
    /* The place in the text after the first word of the object. */
    size_t start;
    CpRvWord uuid;
    CpRvWord name;
    CpRvWord value;
    CpRvWord file;
    CpRvWord link;
    /* The name of the symbol definition of the sheet, if it has one. */
    CpRvWord definition;
    int64_t x;
    int64_t y;
    int64_t x2;
    int64_t y2;
    unsigned angle;
    char mirror;
    unsigned unit;
    unsigned style;
    bool colour;
    bool power;
    bool power_local;
    bool graphic;
    size_t parent;
    CpSchemBox box;
} CpRvItem;

typedef enum {
    CP_RV_FIELD_REFERENCE = 0,
    CP_RV_FIELD_VALUE = 1,
    CP_RV_FIELD_OTHER = 2,
    CP_RV_OWN_TEXT = 3
} CpRvTextKind;

/* A visible text and the area of its ink. */
typedef struct {
    size_t item;
    CpRvTextKind kind;
    CpRvWord text;
    int64_t size;
    CpSchemBox box;
} CpRvText;

/* The connection point of a pin of a symbol. names_net says that KiCad gives
 * net_name to the net of the pin. unit 0 is common to all units. type and name
 * are those of the function that the symbol uses. name is empty in a full map. */
typedef struct {
    size_t item;
    CpRvWord number;
    CpRvWord name;
    CpPinType type;
    unsigned unit;
    int64_t x;
    int64_t y;
    bool hidden;
    bool names_net;
    CpRvWord net_name;
} CpRvPin;

/* The other function of a pin that a placed symbol uses. */
typedef struct {
    CpRvWord number;
    CpRvWord name;
} CpRvAlternate;

/* A symbol or a child sheet in one instance of this sheet. text is the
 * reference of the symbol or the page of the child sheet. */
typedef struct {
    size_t item;
    CpRvWord path;
    CpRvWord text;
    unsigned unit;
} CpRvUse;

typedef struct {
    CpRvWord name;
    size_t pin_start;
    size_t pin_count;
    bool power;
    bool power_local;
    CpSchemBox bodies[CP_CIRCUIT_MAX_UNITS + 1];
} CpRvDefinition;

typedef struct {
    CpRvWord number;
    unsigned unit;
    unsigned style;
    bool hidden;
    int64_t x;
    int64_t y;
    CpPinType type;
    CpRvWord name;
    /* The place of the pin in the text, for its other functions. */
    size_t start;
} CpRvDefinitionPin;

typedef struct {
    CpRvItem items[CP_RV_MAX_ITEMS];
    size_t item_count;
    CpRvText texts[CP_RV_MAX_TEXTS];
    size_t text_count;
    CpRvPin pins[CP_RV_MAX_PINS];
    size_t pin_count;
    CpRvUse uses[CP_RV_MAX_USES];
    size_t use_count;
    CpRvDefinition definitions[CP_RV_MAX_DEFINITIONS];
    size_t definition_count;
    CpRvDefinitionPin definition_pins[CP_RV_MAX_DEFINITION_PINS];
    size_t definition_pin_count;
    CpRvAlternate alternates[CP_RV_MAX_ALTERNATES];
    size_t alternate_count;
    CpRvWord uuid;
    CpRvWord paper;
    CpRvWord title;
    CpRvWord revision;
    CpRvWord root_page;
    int64_t width;
    int64_t height;
    CpKlibSymbol symbol;
    CpSchemPart part;
    char scratch[CP_RV_TEXT_CAP];
    char store[CP_RV_STORE_BYTES];
    size_t stored;
    /* The labels, the ports and the pins with names_net that cp_rv_names_read
     * found, also those after the limit. 0 when it did not read to the end. */
    size_t name_count;
} CpRvMap;

/* Read one sheet file. LIMIT and MALFORMED are the errors. */
CpKlibStatus cp_rv_map_read(CpRvMap *map, const char *text, size_t length);
/* The same for the names of the nets only. The map then has only the objects that
 * connect and the no-connect marks, and no texts, so a drawn object or a text
 * cannot be an error. The text of a pin number has no rule here. KiCad connects a
 * hidden power input of a part to a global net with the name of the pin, so only
 * this map has the names of those pins. */
CpKlibStatus cp_rv_names_read(CpRvMap *map, const char *text, size_t length);
const char *cp_rv_word(const CpRvMap *map, CpRvWord word);

/* Names of nets, in drawings_join.c. */

enum { CP_RV_MAX_DRIVERS = CP_RV_MAX_ITEMS + CP_RV_MAX_PINS };

/* A label, a port, a global label, or a pin with names_net, which has the kind
 * of a symbol and no UUID. own_name says that it is not the pin of a power
 * symbol but a hidden power input. The names with one group are on one net of this
 * sheet: lines connect them, or they have the same text. */
typedef struct {
    CpRvKind kind;
    const char *uuid;
    const char *name;
    int64_t x;
    int64_t y;
    size_t group;
    bool own_name;
} CpRvDriver;

/* What cp_rv_follow follows. A label connects each line at its place, so one net
 * can have wires and buses. CP_RV_ALL_LINES is for such a net. It joins also a
 * wire and a bus that only touch, which KiCad does not do. */
typedef enum {
    CP_RV_WIRES = 0,
    CP_RV_BUSES = 1,
    CP_RV_ALL_LINES = 2
} CpRvLines;

/* Follow the lines of the sheet as KiCad 10 connects them. The result is the
 * number of names. The map must stay until the last cp_rv_driver, and index is
 * below the number. */
size_t cp_rv_follow(const CpRvMap *map, CpRvLines lines);
CpRvDriver cp_rv_driver(size_t index);
/* The group of an item of the map, or of a pin after CP_RV_FIRST_PIN. Objects
 * with one group are on one net of this sheet. */
enum { CP_RV_FIRST_PIN = CP_RV_MAX_ITEMS };
size_t cp_rv_group(size_t node);

/* Shapes, in drawings_shape.c. */

/* How a text is drawn. horizontal is -1 when the text starts at its place, 0
 * when its middle is there and 1 when it ends there. vertical is -1 when the
 * upper edge is at the place and 1 when the lower edge is there. */
typedef struct {
    int64_t x;
    int64_t y;
    unsigned angle;
    int64_t size;
    int64_t width;
    int horizontal;
    int vertical;
    bool hidden;
    bool colour;
    bool named;
    /* The target of a click, for example "#2" for a page. */
    CpRvWord link;
} CpRvLook;

/* The width of one line in the font of KiCad. */
int64_t cp_rv_line_width(const char *text, int64_t size);
/* Turn a place around the origin as a symbol with this angle and mirror. */
void cp_rv_turn(unsigned angle, char mirror, int64_t *x, int64_t *y);
/* The area of a text. owner is the symbol of a field, or NULL. */
CpSchemBox cp_rv_text_area(const char *text, const CpRvLook *look,
                           const CpRvItem *owner);
/* Move the area of the text of a label to where KiCad draws it, and add the
 * outline of a label with a shape. */
CpSchemBox cp_rv_label_area(const char *text, const CpRvLook *look,
                            CpRvKind kind);
/* The size of a paper that KiCad knows by its name. False for another name. */
bool cp_rv_paper(const char *name, int64_t *width, int64_t *height);
bool cp_rv_box_empty(const CpSchemBox *box);
/* True when the areas touch or overlap. */
bool cp_rv_boxes_meet(const CpSchemBox *a, const CpSchemBox *b);
CpSchemBox cp_rv_box_of(int64_t x1, int64_t y1, int64_t x2, int64_t y2);

#endif
