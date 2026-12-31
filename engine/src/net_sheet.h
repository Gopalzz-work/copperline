#ifndef COPPERLINE_NET_SHEET_H
#define COPPERLINE_NET_SHEET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "drawings_map.h"
#include "sheet_marks.h"
#include "snapshot.h"

/* The objects of one sheet file for the findings of the nets, and one use of the
 * file. A node is an item of the map, or a pin of a symbol after
 * CP_RV_FIRST_PIN. */

/* The kinds of the objects, one bit for each CpRvKind, and one for a pin. */
enum {
    CP_NET_SYMBOLS = 1 << CP_RV_SYMBOL,
    CP_NET_SHEETS = 1 << CP_RV_SHEET,
    CP_NET_SHEET_PINS = 1 << CP_RV_SHEET_PIN,
    CP_NET_WIRES = 1 << CP_RV_WIRE,
    CP_NET_BUSES = 1 << CP_RV_BUS,
    CP_NET_ENTRIES = 1 << CP_RV_BUS_ENTRY,
    CP_NET_DOTS = 1 << CP_RV_JUNCTION,
    CP_NET_MARKS = 1 << CP_RV_NO_CONNECT,
    CP_NET_LOCALS = 1 << CP_RV_LABEL,
    CP_NET_GLOBALS = 1 << CP_RV_GLOBAL,
    CP_NET_PORTS = 1 << CP_RV_PORT,
    CP_NET_LABELS = CP_NET_LOCALS | CP_NET_GLOBALS | CP_NET_PORTS,
    CP_NET_DIRECTIVES = 1 << CP_RV_DIRECTIVE,
    CP_NET_PINS = 1 << (CP_RV_GRAPHIC + 1),
    /* What can be a part of a net. */
    CP_NET_CONNECTS = CP_NET_SHEET_PINS | CP_NET_WIRES | CP_NET_BUSES
        | CP_NET_ENTRIES | CP_NET_DOTS | CP_NET_MARKS | CP_NET_LABELS
        | CP_NET_DIRECTIVES | CP_NET_PINS,
    CP_NET_ANY = CP_NET_CONNECTS | CP_NET_SYMBOLS | CP_NET_SHEETS,
    CP_NET_MAX_SPOTS = (2 * CP_RV_MAX_ITEMS) + CP_RV_MAX_PINS
};

/* A place where an object connects. A symbol and a sheet have their own
 * place. */
typedef struct {
    int64_t x;
    int64_t y;
    size_t node;
} CpNetSpot;

/* The lines are in three lists: horizontal by y and left end, vertical by x and
 * upper end, and the others by the left end. */
typedef enum {
    CP_NET_FLAT = 0,
    CP_NET_UPRIGHT = 1,
    CP_NET_SLANTED = 2,
    CP_NET_LINE_LISTS = 3
} CpNetLineList;

typedef struct {
    CpNetSpot spots[CP_NET_MAX_SPOTS];
    size_t order[CP_NET_MAX_SPOTS];
    size_t count;
    size_t lines[CP_NET_LINE_LISTS][CP_RV_MAX_ITEMS];
    size_t line_count[CP_NET_LINE_LISTS];
    int64_t reach[CP_NET_LINE_LISTS][CP_RV_MAX_ITEMS];
    /* The use of each symbol on the sheet, or the number of uses. */
    size_t use_of[CP_RV_MAX_ITEMS];
} CpNetPlaces;

/* known has the UUIDs of the file that the user gave. KiCad gives an object
 * without a UUID another one in each run, so such a UUID says nothing. NULL says
 * that each UUID is known. sheet is the use of the file. */
typedef struct {
    const CpSnapshot *s;
    const CpRvMap *map;
    const CpMarks *known;
    CpNetPlaces *places;
    size_t sheet;
} CpNetSheet;

/* Find the places of all objects and the lines of the file. */
void cp_net_read_places(const CpNetSheet *x);
/* Find the use of each symbol on x->sheet. */
void cp_net_read_uses(const CpNetSheet *x);

bool cp_net_is_pin(size_t node);
const CpRvPin *cp_net_pin(const CpNetSheet *x, size_t node);
/* The name of the pin. "~" is the empty name in a file before KiCad 10. */
const char *cp_net_pin_name(const CpNetSheet *x, size_t node);
/* The item, or the symbol of the pin. */
const CpRvItem *cp_net_item(const CpNetSheet *x, size_t node);
unsigned cp_net_kind(const CpNetSheet *x, size_t node);
/* The UUID of the item or of the symbol, or the empty text. */
const char *cp_net_uuid(const CpNetSheet *x, size_t node);
/* The unit of a placed symbol in this use. */
unsigned cp_net_unit(const CpNetSheet *x, size_t item);
/* False for a pin of a unit that only another use of the file has. */
bool cp_net_is_used(const CpNetSheet *x, size_t node);
const char *cp_net_reference(const CpNetSheet *x, size_t item);

/* All nodes: start at the first one, until the limit. */
size_t cp_net_first(const CpNetSheet *x);
size_t cp_net_next(const CpNetSheet *x, size_t node);
size_t cp_net_limit(const CpNetSheet *x);
/* The first pin of the symbol in the map, or the limit. The other pins of it
 * follow. */
size_t cp_net_first_pin(const CpNetSheet *x, size_t item);

/* The first spot of the order at or after start that is near the item, or the
 * number of spots. KiCad writes a position with the resolution of 100 nm. */
size_t cp_net_near(const CpNetPlaces *places, const CpSnapItem *item,
                   size_t start);

/* The lines that have a place between their ends. Set the step to zero. The
 * result is the next line, or CP_RV_MAX_ITEMS. */
typedef struct {
    size_t list;
    size_t at;
    bool open;
} CpNetStep;
size_t cp_net_line_through(const CpNetSheet *x, const CpNetSpot *spot,
                           CpNetStep *step);

int cp_net_by_number(int64_t left, int64_t right);

#endif
