#ifndef COPPERLINE_REFERENCE_MATH_H
#define COPPERLINE_REFERENCE_MATH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Interval arithmetic for reference circuits. A number is mant * 10^exp with
 * at most 18 digits. Each result that needs more digits is rounded away from
 * the interval, so an interval always contains the exact result. No function
 * uses floating point. */

enum {
    CP_REF_SET_WORDS = 4,
    CP_REF_SET_BITS = 256,
    CP_REF_NUMBER_CAP = 48,
    CP_REF_REPORT_DIGITS = 9
};

typedef struct {
    int64_t mant;
    int exp;
} CpRefNumber;

/* Exponents of the base dimensions volt, ampere, second and degree. */
typedef struct {
    int volt;
    int ampere;
    int second;
    int degree;
} CpRefDims;

typedef struct {
    const char *name;
    CpRefDims dims;
    int exp;
} CpRefUnit;

typedef struct {
    uint64_t bits[CP_REF_SET_WORDS];
} CpRefSet;

/* up holds the inputs that raise the value, down those that lower it. If one
 * input is in both, the bounds can be wider than the possible values. */
typedef struct {
    CpRefNumber lo;
    CpRefNumber hi;
    CpRefDims dims;
    CpRefSet up;
    CpRefSet down;
} CpRefRange;

typedef enum {
    CP_REF_OP_NONE = 0,
    CP_REF_OP_ADD = 1,
    CP_REF_OP_SUBTRACT = 2,
    CP_REF_OP_MULTIPLY = 3,
    CP_REF_OP_DIVIDE = 4,
    CP_REF_OP_COUNT = 5
} CpRefOp;

typedef enum {
    CP_REF_MATH_OK = 0,
    CP_REF_MATH_UNIT = 1,
    CP_REF_MATH_ZERO = 2,
    CP_REF_MATH_RANGE = 3
} CpRefMath;

void cp_ref_set_add(CpRefSet *set, size_t index);
bool cp_ref_set_has(const CpRefSet *set, size_t index);
void cp_ref_set_join(CpRefSet *into, const CpRefSet *from);
bool cp_ref_set_empty(const CpRefSet *set);
bool cp_ref_set_meet(const CpRefSet *left, const CpRefSet *right);

/* The units of the requirements, and also 1, % and degC/W. NULL if unknown. */
const CpRefUnit *cp_ref_unit_find(const char *name);
bool cp_ref_dims_equal(const CpRefDims *left, const CpRefDims *right);
const char *cp_ref_op_name(CpRefOp op);
CpRefOp cp_ref_op_parse(const char *name);
/* The dimensions of a result. False when a sum has two dimensions. */
bool cp_ref_dims_apply(CpRefOp op, const CpRefDims *a, const CpRefDims *b,
                       CpRefDims *out);

/* Make a number from millionths of a unit. False above 18 digits. */
bool cp_ref_number_make(int64_t micro, const CpRefUnit *unit, CpRefNumber *out);
int cp_ref_number_compare(const CpRefNumber *left, const CpRefNumber *right);
/* Make a range of one input. index is its place in up and down. */
bool cp_ref_range_make(const int64_t micro[2], const CpRefUnit *unit,
                       size_t index, CpRefRange *out);
/* Widen a positive value by a tolerance in millionths of one percent, which is
 * from 0 to less than 100 percent. */
bool cp_ref_range_tolerance(CpRefRange *range, int64_t tolerance, size_t index);
CpRefMath cp_ref_range_apply(CpRefOp op, const CpRefRange *a,
                             const CpRefRange *b, CpRefRange *out);
/* True when the bounds can be wider than the possible values. */
bool cp_ref_range_wide(const CpRefRange *range);
/* Write one JSON number in the unit, with at most CP_REF_REPORT_DIGITS digits.
 * up selects the rounding. */
bool cp_ref_number_format(const CpRefNumber *number, const CpRefUnit *unit,
                          bool up, char out[CP_REF_NUMBER_CAP]);

#endif
