#ifndef COPPERLINE_PART_REPORT_H
#define COPPERLINE_PART_REPORT_H

#include <stdbool.h>
#include <stdio.h>
#include "part_resolve.h"
#include "sink.h"

/* Write one copperline.part-check.v1 report. */
bool cp_part_report_write(const CpPartCheck *check, FILE *out);
bool cp_part_report_write_sink(const CpPartCheck *check, CpSink *sink);

const char *cp_part_report_summary(const CpPartCheck *check);

/* What the check did not examine: the items of not_checked in the report. */
enum { CP_PART_MAX_LIMITS = 12 };
typedef struct {
    const char *code;
    const char *message;
} CpPartLimit;
size_t cp_part_report_limits(const CpPartCheck *check,
                             CpPartLimit limits[CP_PART_MAX_LIMITS]);

#endif
