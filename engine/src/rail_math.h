#ifndef COPPERLINE_RAIL_MATH_H
#define COPPERLINE_RAIL_MATH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "requirements.h"

/* Exact integer arithmetic for the rail check. A value is the canonical value
 * of cp_quantity_canonical: 1 V, 1 A and 1 ms are each 10^12 units. A ratio has
 * 10^6 units. No function uses floating point. On an overflow a function
 * returns false and does not change out. */
enum { CP_RAIL_VALUE_CAP = 48 };

typedef enum {
    CP_ROUND_DOWN = 0,
    CP_ROUND_UP = 1
} CpRounding;

bool cp_rail_add(int64_t left, int64_t right, int64_t *out);
bool cp_rail_subtract(int64_t left, int64_t right, int64_t *out);
/* out = value * factor / divisor with one rounding. The operands are not
 * negative and the divisor is positive. The product has 128 bits. */
bool cp_rail_scale(int64_t value, int64_t factor, int64_t divisor,
                   CpRounding rounding, int64_t *out);
/* Write the exact value in V, A or ms, or as a number for no dimension. */
bool cp_rail_format(int64_t value, CpDimension dimension,
                    char out[CP_RAIL_VALUE_CAP]);

#endif
