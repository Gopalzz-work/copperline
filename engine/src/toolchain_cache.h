#ifndef COPPERLINE_TOOLCHAIN_CACHE_H
#define COPPERLINE_TOOLCHAIN_CACHE_H

#include <stdbool.h>
#include <stddef.h>
#include "kicad_adapter.h"

/* The results of the version calls of an installation, for a later request of
 * the same process. An entry belongs to an identity: the paths of the
 * installation and each byte of its executable, its library tables and its
 * sample libraries. Each use reads these files again and compares each byte, so
 * a change with the same path, size and time stamp also gives new calls. The
 * settings and the search for installations are never kept.
 *
 * The executable loads other files, for example its shared libraries. Their
 * bytes are not compared. So only an operation that starts no KiCad process may
 * use these results. A script can start another program, so it has no entry.
 * An installation without an entry gets its calls each time. */
enum {
    CP_CACHE_FILES = 5,
    CP_CACHE_EXECUTABLE_BYTES = 33554432,
    CP_CACHE_TEXT_BYTES = 67108864,
    CP_CACHE_STEP = 262144
};

/* The cache works only between a call with true and a call with false. Outside
 * of them each installation gets its calls. */
void cp_toolchain_cache_use(bool on);
bool cp_toolchain_cache_on(void);
void cp_toolchain_cache_forget(void);
/* The installations of the last period with the cache on. */
void cp_toolchain_cache_counts(size_t *checked, size_t *reused);

/* Steps of the check of one installation. */
/* Give the known result. */
bool cp_toolchain_cache_take(CpCandidate *candidate);
/* Read the identity before the calls. */
void cp_toolchain_cache_watch(const CpCandidate *candidate);
/* Keep the finished result if the identity is still the same. */
void cp_toolchain_cache_keep(const CpCandidate *candidate);

#endif
