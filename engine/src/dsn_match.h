#ifndef COPPERLINE_DSN_MATCH_H
#define COPPERLINE_DSN_MATCH_H

#include <stdint.h>

/* Does a net name match a net class pattern of a KiCad project? */

enum {
    /* The longest pattern, in bytes. */
    CP_DSN_PATTERN_CAP = 512
};

typedef enum {
    CP_DSN_MATCH_NO = 0,
    CP_DSN_MATCH_YES = 1,
    /* The pattern uses a form that this function cannot read in the same way as
     * KiCad: a list of nets, a counted repetition, a letter escape, or an escape
     * at its end. */
    CP_DSN_MATCH_UNKNOWN = 2
} CpDsnMatch;

/* KiCad reads each pattern in two ways, and one of them must match the complete
 * name. The first is a text with the wildcards * and ?. The second is a regular
 * expression, where for example "." is any character. Both texts are UTF-8 and
 * terminated. steps is the work that is left. When it becomes 0, the result is
 * CP_DSN_MATCH_UNKNOWN. */
CpDsnMatch cp_dsn_match(const char *pattern, const char *name, uint64_t *steps);

/* KiCad expands a name with a list in braces, such as MEM{A B}, to the names in
 * the list. It does the same with its own signs for special characters: the name
 * A{slash}B becomes "slash". Return CP_DSN_MATCH_YES and the name when there is
 * one name in the list, or CP_DSN_MATCH_NO when the text has no list. */
CpDsnMatch cp_dsn_bus_member(const char *text, char member[CP_DSN_PATTERN_CAP]);

#endif
