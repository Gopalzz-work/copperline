#ifndef COPPERLINE_FUZZ_SYSTEM_H
#define COPPERLINE_FUZZ_SYSTEM_H

#include <stddef.h>

/* The fuzz modes of the system simulation: system-scenario, system-model,
 * system-variables and system-series. Each reads len bytes of text, and a null
 * byte follows them. A wrong result sets sink to 0xFFFFFFFF. */
void fuzz_system_scenario(const char *text, size_t len, unsigned *sink);
void fuzz_system_model(const char *text, size_t len, unsigned *sink);
void fuzz_system_variables(const char *text, size_t len, unsigned *sink);
void fuzz_system_series(const char *text, size_t len, unsigned *sink);

#endif
