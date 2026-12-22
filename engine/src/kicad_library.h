#ifndef COPPERLINE_KICAD_LIBRARY_H
#define COPPERLINE_KICAD_LIBRARY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "part_record.h"
#include "sexpr.h"

/* Fixed budgets for the installed KiCad 10 libraries. The largest stock
 * library of KiCad 10.0.8 has 15.6 million bytes and 2.4 million tokens. The
 * largest stock symbol has 1924 pins. */
enum {
    CP_KLIB_MAX_BYTES = 33554432,
    CP_KLIB_MAX_TOKENS = 8388608,
    CP_KLIB_MAX_ROWS = 512,
    CP_KLIB_MAX_SYMBOLS = 4096,
    CP_KLIB_MAX_PINS = 4096,
    CP_KLIB_MAX_PADS = 4096,
    CP_KLIB_MAX_ALIAS_DEPTH = 8,
    CP_KLIB_MAX_STACK = 256,
    CP_KLIB_MAX_STYLES = 16,
    CP_KLIB_FILTER_CAP = 1024,
    CP_KLIB_BAD_ANGLE = 1000
};

typedef enum {
    CP_KLIB_OK = 0,
    CP_KLIB_END = 1,
    CP_KLIB_MALFORMED = 2,
    CP_KLIB_LIMIT = 3,
    CP_KLIB_FORMAT = 4
} CpKlibStatus;

/* One row of the installed sym-lib-table or fp-lib-table. file is a plain file
 * or directory name under the library directory. A row that Copperline cannot
 * resolve has supported set to false, so that a search is never complete
 * without it. */
typedef struct {
    char name[CP_NAME_CAP];
    char file[CP_NAME_CAP];
    bool supported;
} CpKlibRow;

typedef struct {
    CpKlibRow rows[CP_KLIB_MAX_ROWS];
    size_t count;
} CpKlibTable;

typedef struct {
    char number[CP_PART_NUMBER_CAP];
    char name[CP_PART_NAME_CAP];
    CpPinType type;
    unsigned unit;
    unsigned style;
    bool hidden;
    bool alternates;
    int64_t x;
    int64_t y;
    unsigned angle;
} CpKlibPin;

/* pins holds one entry for each physical number. The stacked notation [1,2]
 * gives one entry for each number. unit 0 is common to all units.
 * style 0 is common to all body styles. alternates is true for a pin that has
 * alternate functions. angle is the direction from the connection point to the
 * body: 0, 90, 180 or 270, or CP_KLIB_BAD_ANGLE. power_local is true for a
 * power symbol that names a net of one sheet only. */
typedef struct {
    char name[CP_LIB_ID_CAP];
    char extends[CP_LIB_ID_CAP];
    char footprint[CP_FOOTPRINT_CAP];
    char filters[CP_KLIB_FILTER_CAP];
    bool power;
    bool power_local;
    size_t start;
    size_t end;
    unsigned unit_count;
    unsigned style_count;
    CpKlibPin pins[CP_KLIB_MAX_PINS];
    size_t pin_count;
} CpKlibSymbol;

typedef struct {
    char number[CP_PART_NUMBER_CAP];
    int64_t x;
    int64_t y;
    int64_t width;
    int64_t height;
    bool heatsink;
    bool through;
} CpKlibPad;

/* Only copper pads are kept. unnumbered holds the copper pads without a
 * number. A paste pad or an unplated hole is not a copper pad. The outline is
 * the bounding box of the F.Fab graphics. Lengths are in nanometres. */
typedef struct {
    char name[CP_FOOTPRINT_CAP];
    unsigned version;
    CpKlibPad pads[CP_KLIB_MAX_PADS];
    size_t pad_count;
    CpKlibPad unnumbered[CP_KLIB_MAX_PADS];
    size_t unnumbered_count;
    bool has_outline;
    int64_t left;
    int64_t top;
    int64_t right;
    int64_t bottom;
} CpKlibFootprint;

typedef struct {
    CpSexprReader reader;
    unsigned version;
} CpKlibReader;

CpKlibStatus cp_klib_table_parse(const char *text, size_t len, bool symbols,
                                 CpKlibTable *table);
/* Return the row index, or CP_KLIB_MAX_ROWS. */
size_t cp_klib_table_find(const CpKlibTable *table, const char *name);

/* Read the symbols of one library in file order. */
CpKlibStatus cp_klib_reader_init(CpKlibReader *reader, const char *text,
                                 size_t len);
CpKlibStatus cp_klib_reader_next(CpKlibReader *reader, CpKlibSymbol *symbol);
/* Read again one symbol definition that starts at offset start. */
CpKlibStatus cp_klib_symbol_at(const char *text, size_t len, size_t start,
                               CpKlibSymbol *symbol);
CpKlibStatus cp_klib_footprint_parse(const char *text, size_t len,
                                     CpKlibFootprint *footprint);

#endif
