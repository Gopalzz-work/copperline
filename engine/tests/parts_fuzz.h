#ifndef COPPERLINE_PARTS_FUZZ_TYPES_H
#define COPPERLINE_PARTS_FUZZ_TYPES_H

#include <stddef.h>

/* One fuzz input. The function can change the data up to the capacity. The byte
 * after the input is a null byte. The work directory can be NULL. */
typedef struct {
    char *data;
    size_t len;
    size_t capacity;
    const char *work;
} CpFuzzInput;

/* Return 0 for each input that the program handles, also if it refuses the
 * input. Call abort() for a broken property. Add results to sink, so that the
 * compiler keeps the calls. */
typedef int CpPartsFuzz(const CpFuzzInput *input, unsigned *sink);

typedef struct {
    const char *name;
    CpPartsFuzz *run;
} CpPartsFuzzMode;

#endif
