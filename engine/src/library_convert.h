#ifndef COPPERLINE_LIBRARY_CONVERT_H
#define COPPERLINE_LIBRARY_CONVERT_H

#include <stdbool.h>
#include <stddef.h>
#include "kicad_library.h"

/* The comparison of a project symbol library before and after KiCad wrote it
 * in the format of the profile. */

enum {
    CP_CONVERT_MAX_LIBRARIES = 16,
    CP_CONVERT_MAX_BYTES = 4194304
};

typedef struct {
    char name[CP_LIB_ID_CAP];
    size_t start;
    size_t end;
} CpConvertSymbol;

typedef struct {
    CpKlibReader reader;
    CpKlibSymbol symbol;
    CpConvertSymbol before[CP_KLIB_MAX_SYMBOLS];
    CpConvertSymbol after[CP_KLIB_MAX_SYMBOLS];
    char symbol_name[CP_LIB_ID_CAP];
} CpConvertWork;

/* True when each symbol of the library before the conversion is in the library
 * after it, with the same fields, statements, graphics and pins, and nothing
 * else is there. The accepted differences are those of the format only: the new
 * statements with their default value, an empty new field, the place and form of
 * hide, and the text "~" for no data sheet, pin name or pin number, which
 * KiCad writes as an empty text. The name of the first symbol with a
 * difference goes to work->symbol_name. */
bool cp_library_same(const char *before, size_t before_length,
                     const char *after, size_t after_length,
                     CpConvertWork *work);

#endif
