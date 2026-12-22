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

#endif
