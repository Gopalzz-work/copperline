#ifndef COPPERLINE_FUZZ_STOCK_H
#define COPPERLINE_FUZZ_STOCK_H

#include <stddef.h>

/* Fuzz the two stock readers and the check. A line with only "---" separates
 * the request from the response. Without it, both readers get all the text. The
 * process aborts when a result breaks a rule of docs/stock-check.md. */
void cp_fuzz_stock(const char *text, size_t len, unsigned *sink);

#endif
