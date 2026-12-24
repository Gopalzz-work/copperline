#ifndef COPPERLINE_SHEET_PINS_H
#define COPPERLINE_SHEET_PINS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "kicad_library.h"
#include "sheet_marks.h"
#include "uuid.h"

/* The pins of the placed symbols, for the electrical rules check of KiCad.
 *
 * For a symbol that is off the grid, KiCad reports the first pin in the list of
 * the symbol. A placed symbol has its pins in the file, each with a UUID. KiCad
 * adds each pin that the file does not have, and the order of these pins is
 * random in each run. So a private copy gets the absent pins in a fixed order,
 * each with a fixed UUID. The files of the user do not change. */
enum {
    CP_PINS_MAX_DEFINITIONS = 1024,
    CP_PINS_MAX = 65536
};

/* A part of the text of the sheet. */
typedef struct {
    size_t start;
    size_t length;
} CpPinWord;

typedef struct {
    CpPinWord name;
    size_t start;
    size_t count;
} CpPinDefinition;

typedef struct {
    CpPinWord number;
    unsigned style;
} CpPinDefined;

/* A pin in the group of a placed symbol. alternate is the group of its other
 * function, or empty. known is false for a UUID that KiCad made or that is
 * absent. */
typedef struct {
    CpPinWord group;
    CpPinWord number;
    CpPinWord alternate;
    bool known;
} CpPinEntry;

/* An added pin, with the UUID and the place of its symbol. Two pins of a symbol
 * can have one number, and KiCad then gives them to the entries of the file in a
 * random order. So only the symbol is certain. */
typedef struct {
    char uuid[CP_UUID_TEXT_CAP];
    char symbol[CP_UUID_CAP];
    int64_t x;
    int64_t y;
} CpPinPlace;

typedef struct {
    CpKlibSymbol symbol;
    CpPinDefinition definitions[CP_PINS_MAX_DEFINITIONS];
    size_t definition_count;
    CpPinDefined pins[CP_PINS_MAX];
    size_t pin_count;
    CpPinEntry entries[CP_PINS_MAX];
    size_t entry_count;
    size_t pin_order[CP_PINS_MAX];
    size_t entry_order[CP_PINS_MAX];
    /* The added pins of all files since the last cp_pins_reset. The list has
     * no pin after its limit, and none of a symbol without a UUID. */
    CpPinPlace places[CP_PINS_MAX];
    size_t place_count;
} CpPinWork;

typedef struct {
    /* The text of a sheet file, and its name in the project. */
    const char *text;
    size_t length;
    const char *file;
    /* The UUIDs of this file, and those of the file that the user gave. A UUID
     * that only this file has came from a save by KiCad. */
    const CpMarks *own;
    const CpMarks *known;
} CpPinSheet;

void cp_pins_reset(CpPinWork *work);
/* Write the sheet with a complete list of pins in each placed symbol. written
 * is 0 when each symbol already has it, and the output is then not valid. The
 * result depends only on the texts and the file name. */
CpKlibStatus cp_pins_complete(CpPinWork *work, const CpPinSheet *sheet,
                              char *out, size_t cap, size_t *written);
/* The symbol of an added pin with this UUID, or NULL. */
const CpPinPlace *cp_pins_place(const CpPinWork *work, const char *uuid);

#endif
