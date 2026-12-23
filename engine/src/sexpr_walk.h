#ifndef COPPERLINE_SEXPR_WALK_H
#define COPPERLINE_SEXPR_WALK_H

#include <stdint.h>
#include "kicad_library.h"
#include "sexpr.h"

/* Steps through the groups of a KiCad file that can be damaged or hostile.
 * Each step is bounded by the token budget of the reader. Lengths are in
 * nanometres. */
enum { CP_WALK_WORD_CAP = 64 };

/* Read one token. The end of the text is malformed. */
CpKlibStatus cp_walk_next(CpSexprReader *r, CpSexprToken *token);
/* Read tokens until the depth is below the depth of the open group. */
CpKlibStatus cp_walk_skip(CpSexprReader *r, unsigned depth);
/* Read the next child of a group. CP_KLIB_END means that the group closed. A
 * child group leaves the reader after its keyword and gives CP_KLIB_OK. */
CpKlibStatus cp_walk_child(CpSexprReader *r, char keyword[CP_WALK_WORD_CAP]);
CpKlibStatus cp_walk_text(CpSexprReader *r, char *out, size_t cap);
CpKlibStatus cp_walk_length(CpSexprReader *r, int64_t *out);
CpKlibStatus cp_walk_point(CpSexprReader *r, int64_t *x, int64_t *y);
CpKlibStatus cp_walk_version(CpSexprReader *r, unsigned *out);
/* Open the root group with this keyword. */
CpKlibStatus cp_walk_open(CpSexprReader *r, const char *text, size_t len,
                          const char *word);
/* Only white space can follow the root group. */
CpKlibStatus cp_walk_close(CpSexprReader *r);

#endif
