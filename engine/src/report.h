#ifndef COPPERLINE_REPORT_H
#define COPPERLINE_REPORT_H

#include <stdbool.h>
#include <stdio.h>
#include "inspect.h"
#include "roundtrip.h"
#include "sink.h"

/* Write the summary sentence of a successful inspection. */
void cp_report_summary(const CpContext *context, char *out, size_t cap);
bool cp_report_write(const CpContext *context, FILE *out);
bool cp_report_write_sink(const CpContext *context, CpSink *w);
bool cp_roundtrip_report_write(const CpContext *context,
                               const CpRoundtripResult *result, FILE *out);

#endif
