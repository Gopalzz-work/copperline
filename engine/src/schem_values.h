#ifndef COPPERLINE_SCHEM_VALUES_H
#define COPPERLINE_SCHEM_VALUES_H

#include <stdbool.h>
#include <stddef.h>
#include "schem.h"
#include "schem_plan.h"

enum { CP_AMOUNT_DIGITS = 64 };

typedef enum {
    CP_AMOUNT_ANY = 0,
    CP_AMOUNT_OHM = 1,
    CP_AMOUNT_FARAD = 2,
    CP_AMOUNT_HENRY = 3,
    CP_AMOUNT_HERTZ = 4
} CpAmountUnit;

/* An exact decimal number: digits without a zero at the start or the end,
 * times ten to the power of exponent. Zero has no digits. */
typedef struct {
    char digits[CP_AMOUNT_DIGITS];
    size_t count;
    int exponent;
    CpAmountUnit unit;
} CpAmount;

/* Read a JSON number that is not negative. */
bool cp_amount_from_number(const char *text, CpAmountUnit unit, CpAmount *out);
/* Read a value such as 10k, 4k7, 4.7 uF or 100n/50V. The text after a space or
 * the character / is a comment. */
bool cp_amount_from_text(const char *text, CpAmount *out);
/* True for the same number, and the same unit if both have one. */
bool cp_amount_same(const CpAmount *left, const CpAmount *right);
/* Write each digit in the notation of KiCad: 10k, 4.7u, 16MHz. */
bool cp_amount_write(const CpAmount *amount, char out[CP_NAME_CAP]);

/* True for a field that is compared, so that the plan can override it. */
bool cp_schem_field_compared(CpCircuitField field);
/* Set the value of one component, and compare each part number and value of the
 * circuit with the part record and the value. */
bool cp_schem_take_values(CpSchematic *design, const CpSchemPlan *plan,
                          size_t component, CpSchemError *error);

#endif
