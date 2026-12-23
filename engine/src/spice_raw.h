#ifndef COPPERLINE_SPICE_RAW_H
#define COPPERLINE_SPICE_RAW_H

#include <stdbool.h>
#include <stddef.h>
#include "spice_bench.h"

/* The result file of ngspice in its text format, and the measurements. */
enum {
    CP_RAW_MAX_POINTS = 262144,
    CP_RAW_NAME_CAP = 64,
    CP_RAW_MAX_VARIABLES = 16
};

typedef enum {
    CP_RAW_OK = 0,
    /* The analysis gave no point. ngspice can exit with 0 in this case. */
    CP_RAW_EMPTY = 1,
    CP_RAW_MISSING_VARIABLE = 2,
    CP_RAW_MALFORMED = 3,
    CP_RAW_LIMIT = 4,
    /* A value is not a finite number. */
    CP_RAW_NOT_FINITE = 5
} CpRawStatus;

/* y is the voltage or the current for each x. x is the time or the frequency,
 * and does not decrease. An operating point has one point with x = 0. For AC,
 * y is the amplitude of the complex difference of plus and minus. */
typedef struct {
    double x[CP_RAW_MAX_POINTS];
    double y[CP_RAW_MAX_POINTS];
    size_t count;
} CpSpiceWave;

/* minus is NULL for the ground and for a current. */
typedef struct {
    CpBenchAnalysis analysis;
    const char *plus;
    const char *minus;
} CpRawRequest;

CpRawStatus cp_spice_raw_read(const char *text, size_t length,
                              const CpRawRequest *request, CpSpiceWave *wave);

/* The numbers of a measurement for one run in SI units. */
typedef struct {
    CpBenchFunction function;
    bool rising;
    double level;
    double to_level;
    double at;
    double start;
    double stop;
} CpSpiceMeasure;

typedef enum {
    CP_MEASURE_OK = 0,
    /* value is the time in which the event was expected, in seconds. */
    CP_MEASURE_NO_EVENT = 1,
    /* The result ends before stop: the solver gave up. */
    CP_MEASURE_SHORT = 2,
    CP_MEASURE_INVALID = 3
} CpMeasureStatus;

CpMeasureStatus cp_spice_measure(const CpSpiceWave *wave,
                                 const CpSpiceMeasure *measure, double *value);

#endif
