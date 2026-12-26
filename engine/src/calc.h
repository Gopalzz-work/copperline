#ifndef COPPERLINE_CALC_H
#define COPPERLINE_CALC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The result that all physics calculators share: a value, its unit, the model,
 * the error, the valid range and the state. All values are in the unit of
 * CpCalcUnit, without a prefix. Lengths of the board are whole nanometres, as
 * in the board reader. A zeroed result is NOT CHECKED. */

typedef enum {
    CP_CALC_RATIO = 0,
    CP_CALC_METRE = 1,
    CP_CALC_SQUARE_METRE = 2,
    CP_CALC_SECOND = 3,
    CP_CALC_HERTZ = 4,
    CP_CALC_VOLT = 5,
    CP_CALC_AMPERE = 6,
    CP_CALC_WATT = 7,
    CP_CALC_OHM = 8,
    CP_CALC_HENRY = 9,
    CP_CALC_FARAD = 10,
    CP_CALC_DEGC = 11,   /* A temperature. */
    CP_CALC_KELVIN = 12, /* A temperature difference. */
    CP_CALC_PER_KELVIN = 13,
    CP_CALC_OHM_METRE = 14,
    CP_CALC_OHM_PER_METRE = 15,
    CP_CALC_HENRY_PER_METRE = 16,
    CP_CALC_FARAD_PER_METRE = 17,
    CP_CALC_SECOND_PER_METRE = 18,
    CP_CALC_AMPERE_PER_SQUARE_METRE = 19,
    CP_CALC_WATT_PER_METRE_KELVIN = 20,
    CP_CALC_WATT_PER_SQUARE_METRE_KELVIN = 21,
    CP_CALC_KELVIN_PER_WATT = 22,
    CP_CALC_UNIT_COUNT = 23
} CpCalcUnit;

typedef enum {
    CP_CALC_NOT_CHECKED = 0,
    CP_CALC_CALCULATED = 1,
    CP_CALC_OPEN = 2 /* Between start and finish. Report it as NOT CHECKED. */
} CpCalcState;

/* Why a result is NOT CHECKED. */
typedef enum {
    CP_CALC_REASON_UNFINISHED = 0,
    CP_CALC_REASON_NONE = 1,          /* The value is calculated. */
    CP_CALC_REASON_MISSING_INPUT = 2, /* An input is not stated. */
    CP_CALC_REASON_INVALID_INPUT = 3,
    CP_CALC_REASON_OUTSIDE_MODEL_RANGE = 4,
    CP_CALC_REASON_NOTHING_EXAMINED = 5,
    CP_CALC_REASON_NOT_CONVERGED = 6, /* The error is above that of the model. */
    CP_CALC_REASON_NOT_PROVEN = 7,    /* No proof gives the error of the model. */
    CP_CALC_REASON_COUNT = 8
} CpCalcReason;

/* A model has at most this number of limits. */
enum { CP_CALC_LIMIT_CAP = 32 };

/* The range of one input in which a model is valid. Both ends are included. */
typedef struct {
    const char *input;
    CpCalcUnit unit;
    double low;
    double high;
} CpCalcLimit;

/* What the range from low to high means. */
typedef enum {
    CP_CALC_ERROR_ESTIMATE = 0,
    /* The exact solution of the equations of the model is in the range. The
     * difference between the model and a real board is not in it, unless the
     * error text of the model says so. */
    CP_CALC_ERROR_BOUND = 1
} CpCalcErrorKind;

/* A model is constant data. Reports show all texts. */
typedef struct {
    const char *id;     /* A new version of a model has a new name. */
    const char *method; /* What the model calculates. */
    const char *source; /* Where the equations come from. */
    const char *error;  /* What the error includes and what it does not. */
    CpCalcErrorKind error_kind;
    const CpCalcLimit *limits;
    size_t limit_count;
} CpCalcModel;

typedef struct {
    const CpCalcModel *model;
    CpCalcState state;
    CpCalcReason reason;
    CpCalcUnit unit;
    bool has_value; /* A value that is NOT CHECKED can only guide. */
    double value;
    double low;  /* The error range. It is not always symmetrical. */
    double high;
    uint32_t examined;   /* One bit for each limit of the model. */
    const char *subject; /* The input that the reason names, or NULL. */
    CpCalcLimit limit;   /* For OUTSIDE_MODEL_RANGE: the range, */
    double given;        /* and the input that is outside. */
} CpCalcResult;

/* The limits for a value. A limit that is not set has no effect. */
typedef struct {
    CpCalcUnit unit;
    bool has_min;
    bool has_max;
    double min;
    double max;
} CpCalcBounds;

typedef enum {
    CP_CALC_VERDICT_NOT_CHECKED = 0,
    CP_CALC_VERDICT_PASS = 1,
    CP_CALC_VERDICT_FAIL = 2,
    /* A limit is between low and high. Report NOT CHECKED: the model is not
     * accurate enough to decide. */
    CP_CALC_VERDICT_UNDECIDED = 3
} CpCalcVerdict;

/* "" for a ratio or an unknown unit. */
const char *cp_calc_unit_text(CpCalcUnit unit);
/* A word for the report, such as "outside_model_range". */
const char *cp_calc_reason_text(CpCalcReason reason);

/* Convert a number with a unit such as "mil", "nH" or "mohm". False if the unit
 * is not known, is not of the kind that the input needs, or the number is not
 * finite. */
bool cp_calc_quantity(double number, const char *unit, CpCalcUnit needed,
                      double *out);
/* Convert a value of a result to another unit of the same kind for a report. */
bool cp_calc_express(double value, CpCalcUnit from, const char *unit,
                     double *out);
/* Convert a length to the nearest nanometre. False also outside the range of a
 * board coordinate. */
bool cp_calc_length_nm(double number, const char *unit, int32_t *nm);

/* A calculator calls start, then require for each limit of the model, then
 * finish one time. The result is calculated only if all limits were examined and
 * nothing refused it. Use refuse, not require, for an input that is missing. The
 * first reason stays, but each other reason replaces MISSING_INPUT. The model
 * must have all its texts. */
void cp_calc_start(CpCalcResult *result, const CpCalcModel *model,
                   CpCalcUnit unit);
/* Compare an input with a limit of the model. False if it is outside or not
 * finite. */
bool cp_calc_require(CpCalcResult *result, size_t limit, double given);
/* The same for a range that depends on other inputs. */
bool cp_calc_require_range(CpCalcResult *result, const CpCalcLimit *range,
                           double given);
/* Refuse the result, also after finish. For OUTSIDE_MODEL_RANGE use require.
 * Without a usable reason the result is UNFINISHED. */
void cp_calc_refuse(CpCalcResult *result, CpCalcReason reason,
                    const char *subject);
/* Refuse the result for the same reason as a part of it that is not calculated.
 * True if the part is calculated. */
bool cp_calc_use(CpCalcResult *result, const CpCalcResult *part);
/* Store the value and its error range. After MISSING_INPUT a usable value stays
 * as a guide. After each other reason there is no value. A second call refuses
 * the result. True if the result is calculated. */
bool cp_calc_finish(CpCalcResult *result, double value, double low,
                    double high);

/* Pass only if the full error range is inside the limits, and fail only if it is
 * fully outside. A result that is not calculated, another unit, no limit or a
 * limit that is not finite gives NOT CHECKED. */
CpCalcVerdict cp_calc_judge(const CpCalcResult *result,
                            const CpCalcBounds *bounds);

#endif
