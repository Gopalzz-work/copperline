#ifndef COPPERLINE_SYMBOL_PINS_H
#define COPPERLINE_SYMBOL_PINS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sexpr_walk.h"

/* The pins of one symbol definition in a sheet, one by one. The reader of a
 * library refuses what a part record cannot have, for example a long pin number.
 * KiCad reads such a sheet, so this reader keeps each text as it is. */

/* name and number are tokens of the text, or empty. start is the offset after
 * the keyword of the pin. unit 0 is common to all units, and style 0 to all body
 * styles. */
typedef struct {
    CpPinType type;
    bool hidden;
    unsigned unit;
    unsigned style;
    int64_t x;
    int64_t y;
    CpSexprToken name;
    CpSexprToken number;
    size_t start;
} CpSymbolPin;

/* power and power_local are complete after CP_KLIB_END. */
typedef struct {
    CpSexprReader reader;
    unsigned depth;
    bool in_unit;
    unsigned unit;
    unsigned style;
    bool power;
    bool power_local;
} CpSymbolPins;

/* The reader is after the name of the definition. */
void cp_symbol_pins_start(CpSymbolPins *pins, const CpSexprReader *reader);
/* Read the next pin. CP_KLIB_END means that the definition closed, and the
 * reader is then after it. */
CpKlibStatus cp_symbol_pins_next(CpSymbolPins *pins, CpSymbolPin *pin);
/* The text of a name or a number, also without quotation marks. */
CpSexprStatus cp_symbol_text(const CpSexprReader *reader,
                             const CpSexprToken *token, char *out, size_t cap);
/* The type of the other function of a pin with this name, or
 * CP_PIN_TYPE_NONE. start is the member of the pin. scratch is for a name. */
CpPinType cp_symbol_pin_alternate(const CpSexprReader *reader, size_t start,
                                  const char *name, char *scratch, size_t cap);

#endif
