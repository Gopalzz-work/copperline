#ifndef COPPERLINE_STOCK_REPORT_H
#define COPPERLINE_STOCK_REPORT_H

#include <stdbool.h>
#include <stdio.h>
#include "sink.h"
#include "stock.h"

/* Write one copperline.stock-check.v1 report. */
bool cp_stock_report_write(const CpStockCheck *check, FILE *out);
bool cp_stock_report_write_sink(const CpStockCheck *check, CpSink *sink);

#endif
