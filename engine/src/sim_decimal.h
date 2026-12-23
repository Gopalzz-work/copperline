#ifndef COPPERLINE_SIM_DECIMAL_H
#define COPPERLINE_SIM_DECIMAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "requirements.h"

/* Exact conversions between the decimal text of a simulator and integers. A
 * step is the unit of the integer. It is the step of cp_quantity_canonical:
 * 1e-12 of the SI unit for a voltage, a current, a power, a resistance and an
 * inductance, 1e-18 F, 1e-15 s, and 1e-6 for Hz and degC. */
enum {
    CP_SIM_DECIMAL_MAX_CHARS = 64,
    CP_SIM_VALUE_CAP = 48
};

typedef enum {
    CP_SIM_DECIMAL_OK = 0,
    CP_SIM_DECIMAL_MALFORMED = 1,
    CP_SIM_DECIMAL_RANGE = 2
} CpSimDecimalStatus;

/* Read one decimal: a sign, digits, a point with digits and an exponent of at
 * most three digits. The result is its value times 10^places, rounded half
 * away from zero. nan, inf, an empty text and other characters are malformed.
 * Places are from 0 to 18. */
CpSimDecimalStatus cp_sim_decimal_parse(const char *text, size_t len,
                                        int places, int64_t *out);
/* The number of decimal places of one step of the dimension. */
bool cp_sim_places(CpDimension dimension, int *places);
/* The SI unit of a dimension, and its name in a Modelica model. */
CpUnit cp_sim_si_unit(CpDimension dimension);
const char *cp_sim_model_unit(CpDimension dimension);
/* Write the exact value in the SI unit as <micro>e<exponent>. */
bool cp_sim_override_text(const CpQuantity *quantity, char *out, size_t cap);
/* Write steps as an exact decimal in the SI unit, without the unit name. */
bool cp_sim_value_text(int64_t steps, CpDimension dimension, char *out,
                       size_t cap);
/* The value in the SI unit, for the judgement of a run. Only this function
 * uses floating point. */
bool cp_sim_steps_to_si(int64_t steps, CpDimension dimension, double *value);

#endif
