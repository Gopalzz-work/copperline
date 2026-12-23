#ifndef COPPERLINE_FUZZ_SIMULATE_H
#define COPPERLINE_FUZZ_SIMULATE_H

#include <stdbool.h>
#include <stddef.h>

/* The fuzz modes of the circuit simulation: circuit-bench, spice-model and
 * spice-raw. False for another mode. text ends with a null byte. sink gets
 * 0xFFFFFFFF if a result breaks a rule. */
bool fuzz_simulate(const char *mode, const char *text, size_t length,
                   unsigned *sink);

#endif
