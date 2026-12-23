#ifndef COPPERLINE_FUZZ_REFERENCE_H
#define COPPERLINE_FUZZ_REFERENCE_H

#include <stddef.h>

/* The input holds a circuit file, the byte 0x1E and a design file. The second
 * file is optional. A loaded design also drives the check, the binding and
 * both writers. */
void fuzz_reference_design(char *text, size_t len, unsigned *sink);
/* The input holds a binding. */
void fuzz_reference_binding(char *text, size_t len, unsigned *sink);

#endif
