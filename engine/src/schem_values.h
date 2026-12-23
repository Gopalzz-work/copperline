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
    CP_AMOUNT_HERTZ = 4,
    CP_AMOUNT_VOLT = 5,
    CP_AMOUNT_AMPERE = 6,
    CP_AMOUNT_WATT = 7,
    CP_AMOUNT_PERCENT = 8
} CpAmountUnit;

/* An exact decimal number: digits without a zero at the start or the end,
 * times ten to the power of exponent. Zero has no digits. */
typedef struct {
    char digits[CP_AMOUNT_DIGITS];
    size_t count;
    int exponent;
    CpAmountUnit unit;
} CpAmount;

/* Read a JSON number that is not negative. A number with 16 digits or more that
 * is only the noise of a double becomes its short decimal. */
bool cp_amount_from_number(const char *text, CpAmountUnit unit, CpAmount *out);
/* Read the amount at the start of a value such as 10k, 4k7, 1/4W, 4.7 uF or
 * 100n/50V. rest is the place of the text after it, for example 50V. This
 * function does not judge that text. */
bool cp_amount_from_text(const char *text, CpAmount *out, size_t *rest);
/* True for the same number and unit. A missing ohm, farad, henry or hertz makes
 * no difference. */
bool cp_amount_same(const CpAmount *left, const CpAmount *right);
/* Compare two amounts and the texts after them. EQUAL needs both to be equal:
 * a voltage, current, power or percentage as an amount, and each other word by
 * its bytes. AMOUNT_ONLY means that only one side has a text. NOT_COMPARED is
 * each difference. */
CpStatementResult cp_value_match(const CpAmount *left, const char *left_rest,
                                 const CpAmount *right, const char *right_rest);
/* Write each digit in the notation of KiCad: 10k, 4.7u, 16MHz. */
bool cp_amount_write(const CpAmount *amount, char out[CP_NAME_CAP]);

/* True for a field that is compared, so that the plan can override it. */
bool cp_schem_field_compared(CpCircuitField field);
/* Set the value of one component, and compare each part number and value of the
 * circuit with the part record and the value. */
bool cp_schem_take_values(CpSchematic *design, const CpSchemPlan *plan,
                          size_t component, CpSchemError *error);

#endif
