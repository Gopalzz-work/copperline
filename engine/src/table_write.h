#ifndef COPPERLINE_TABLE_WRITE_H
#define COPPERLINE_TABLE_WRITE_H

#include <stdbool.h>
#include "sink.h"

/* Write one cell of a CSV table (RFC 4180) and its separator, or the end of the
 * line after the last cell. A spreadsheet can run a text that starts as a
 * formula, so such a text gets an apostrophe before it. */
void cp_csv_cell(CpSink *sink, const char *text, bool last);

#endif
