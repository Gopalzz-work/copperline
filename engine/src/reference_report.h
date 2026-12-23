#ifndef COPPERLINE_REFERENCE_REPORT_H
#define COPPERLINE_REFERENCE_REPORT_H

#include <stdbool.h>
#include <stdio.h>
#include "reference_run.h"

/* Write the report of a check. status is the result of cp_ref_run. */
bool cp_ref_report_write(const CpRefWork *work, CpStatus status, FILE *out);
/* Write the instances as Circuit JSON. The check has no blockers. Return false
 * with error set when a pin has a number that the format cannot state. */
bool cp_ref_circuit_write(CpRefWork *work, FILE *out);

#endif
