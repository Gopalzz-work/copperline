#ifndef COPPERLINE_UUID_H
#define COPPERLINE_UUID_H

#include <stdbool.h>
#include <stddef.h>

enum { CP_UUID_TEXT_CAP = 37 };

/* The fixed namespace of all Copperline identifiers. Do not change it: each
 * identifier in each generated project depends on it. */
const char *cp_uuid_namespace(void);
/* RFC 9562 UUID version 5 in the Copperline namespace. The name is the parts
 * with one line feed between two parts. No part can contain a line feed, so
 * two different lists never give the same name. Return false for a part with a
 * line feed. */
bool cp_uuid_v5(const char *const *parts, size_t count,
                char out[CP_UUID_TEXT_CAP]);

#endif
