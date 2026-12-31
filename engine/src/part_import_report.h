#ifndef COPPERLINE_PART_IMPORT_REPORT_H
#define COPPERLINE_PART_IMPORT_REPORT_H

#include <stdbool.h>
#include "part_import.h"
#include "sink.h"

/* Write the draft part record. It leaves out each member that the response
 * does not support, so the part check reports the member as missing. */
bool cp_part_import_draft_write(const CpPartImport *import, CpSink *sink);
/* Write the report. draft holds import->draft_length checked bytes. */
bool cp_part_import_report_write(const CpPartImport *import, const char *draft,
                                 CpSink *sink);

#endif
