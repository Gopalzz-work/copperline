#ifndef COPPERLINE_FUZZ_VARY_H
#define COPPERLINE_FUZZ_VARY_H

#include <stdbool.h>
#include <stddef.h>

/* The fuzz modes of the variation study: variation-study and
 * variation-samples. False for another mode. text ends with a null byte. sink
 * gets 0xFFFFFFFF if a result breaks a rule. */
bool fuzz_vary(const char *mode, const char *text, size_t length,
               unsigned *sink);

#endif
