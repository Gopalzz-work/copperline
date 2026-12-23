#ifndef COPPERLINE_CIRCUIT_REPORT_H
#define COPPERLINE_CIRCUIT_REPORT_H

#include <stdbool.h>
#include <stdio.h>
#include "circuit_inspect.h"
#include "sink.h"

/* Write one compact JSON report and a trailing newline to out. Success reports
 * carry schema, ok, operation, graph and summary. Error reports carry schema,
 * ok, operation and error, and omit any graph. Returns false on a write failure
 * or invalid report state. */
bool cp_circuit_report_write(const CpCircuitInspect *inspect, FILE *out);
bool cp_circuit_report_write_sink(const CpCircuitInspect *inspect, CpSink *w);

/* Write the summary sentence of a successful inspection. */
void cp_circuit_report_summary(const CpCircuitGraph *graph, char *out,
                               size_t cap);

#endif
