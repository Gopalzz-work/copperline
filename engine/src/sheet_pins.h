#ifndef COPPERLINE_SHEET_PINS_H
#define COPPERLINE_SHEET_PINS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "kicad_library.h"
#include "sheet_marks.h"
#include "snapshot.h"
#include "uuid.h"

/* The pins of the placed symbols, for the electrical rules check of KiCad.
 *
 * For a symbol that is off the grid, KiCad reports the first pin in the list of
 * the symbol. A placed symbol has its pins in the file, each with a UUID. KiCad
 * adds each pin that the file does not have, and the order of these pins is
 * random in each run. So a private copy gets the absent pins in a fixed order,
 * each with a fixed UUID. The files of the user do not change. */
enum {
    /* As CP_READ_MAX_DEFINITIONS, so a sheet that can be read is in the limit. */
    CP_PINS_MAX_DEFINITIONS = 2048,
    CP_PINS_MAX = 65536
};

/* A part of the text of the sheet. atom is false for a string, which can have
 * escapes. */
typedef struct {
    size_t start;
    size_t length;
    bool atom;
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
    char uuid[CP_UUID_CAP];
    CpPinWord group;
    CpPinWord number;
    CpPinWord alternate;
    bool known;
} CpPinEntry;

/* A pin of a finding that is certain only with the UUID and the place of its
 * symbol: each added pin, and each pin of a symbol that has two pins with one
 * number. KiCad gives such pins to the entries of the file in a random order.
 * twice says that the number of this pin is not the only one, so its UUID can
 * be at another pin in the next run. symbol is empty for a symbol without a
 * UUID in the file. */
typedef struct {
    char uuid[CP_UUID_CAP];
    char symbol[CP_UUID_CAP];
    int64_t x;
    int64_t y;
    bool twice;
} CpPinPlace;

typedef struct {
    CpPinDefinition definitions[CP_PINS_MAX_DEFINITIONS];
    size_t definition_count;
    CpPinDefined pins[CP_PINS_MAX];
    size_t pin_count;
    CpPinEntry entries[CP_PINS_MAX];
    size_t entry_count;
    size_t pin_order[CP_PINS_MAX];
    size_t entry_order[CP_PINS_MAX];
    /* The pins of all files since the last cp_pins_reset. */
    CpPinPlace places[CP_PINS_MAX];
    size_t place_count;
    size_t place_order[CP_PINS_MAX];
    size_t sorted_count;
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
 * result depends only on the texts and the file name. A definition that this
 * reader cannot read is an error, because its pins would stay random. */
CpKlibStatus cp_pins_complete(CpPinWork *work, const CpPinSheet *sheet,
                              char *out, size_t cap, size_t *written);
/* The place of the pin with this UUID, or NULL when the pin is certain. */
const CpPinPlace *cp_pins_place(CpPinWork *work, const char *uuid);
/* Settle the items of the findings that have such a pin.
 *
 * KiCad reports a symbol that is off the grid at one of its pins. The UUID, the
 * place and the reference of the symbol then stand for the pin. A symbol without
 * a UUID has no UUID here. Each unit of a part is a symbol with its own UUID.
 *
 * In another finding, the place and the text of the pin are certain, but the
 * UUID can be that of the other pin with the same number, so it goes away. */
void cp_pins_settle(CpPinWork *work, CpSnapshot *snapshot);

#endif
