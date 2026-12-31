#ifndef COPPERLINE_PCB_MATH_H
#define COPPERLINE_PCB_MATH_H

#include <stdbool.h>
#include <stdint.h>
#include "pcb_model.h"

/* Width calculations with integers. Each rounding makes the width larger. */
enum {
    CP_PCB_LOG_BITS = 28,
    CP_PCB_LOG_ERROR = 2, /* The largest error of cp_pcb_log2 in its units. */
    CP_PCB_MM_CAP = 32
};

/* The binary logarithm of a positive value with CP_PCB_LOG_BITS binary
 * places. The exact value is not below the result and is less than the result
 * plus CP_PCB_LOG_ERROR. The result does not decrease when the value
 * increases. */
int64_t cp_pcb_log2(uint64_t value);
/* The least width of a conductor for this current and temperature rise. The
 * caller checks the valid range of the method. Return false if no width up to
 * CP_PCB_MAX_LENGTH is sufficient. */
bool cp_pcb_width_for_current(const CpPcbMethod *method, int64_t current,
                              int64_t rise, int64_t thickness, int64_t *width);

typedef struct {
    int64_t current;
    int64_t length;
    int64_t thickness;
    int64_t budget;      /* The voltage drop. */
    int64_t temperature; /* The highest temperature of the conductor. */
} CpPcbDrop;

/* The least width of a conductor for this voltage drop. */
bool cp_pcb_width_for_drop(const CpPcbCopper *copper, const CpPcbDrop *drop,
                           int64_t *width);
/* Write nanometres as an exact number of millimetres without a unit. */
bool cp_pcb_format_mm(int64_t value, char out[CP_PCB_MM_CAP]);
/* Write 10^-6 units as an exact number. */
bool cp_pcb_format_micro(int64_t value, char out[CP_PCB_MM_CAP]);

#endif
