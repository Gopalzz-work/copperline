#ifndef COPPERLINE_REPORT_H
#define COPPERLINE_REPORT_H

#include <stdbool.h>
#include <stdio.h>
#include "inspect.h"
#include "roundtrip.h"

bool cp_report_write(const CpContext *context, FILE *out);
bool cp_roundtrip_report_write(const CpContext *context,
                               const CpRoundtripResult *result, FILE *out);

#endif
