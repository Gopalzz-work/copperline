#ifndef COPPERLINE_LIBRARY_GUARD_H
#define COPPERLINE_LIBRARY_GUARD_H

#include <stdbool.h>
#include "cp_limits.h"
#include "platform/platform.h"
#include "toolchain.h"

/* Protection of directories that a command only reads. The comparison uses the
 * identity of the directory on the file system: device and inode, or volume and
 * file number. A link in a path or other letter case makes no difference. */

/* True when directory is root or is below it. Both must exist. directory must
 * be a canonical path. */
bool cp_guard_is_inside(const char *root, const char *directory);
/* True when directory is in the libraries of a candidate installation: in its
 * share directory beside the program, if it has a library directory, or the one of
 * KICAD_SHARE, in a directory behind it, or in the directory of a library of its
 * installed tables. A row that Copperline cannot resolve has no directory, and a
 * table that cannot be read adds none. The answer is also true if a protected directory or a library is there but
 * has no identity, and if the search for installations was not complete or did
 * not run. Ask cp_toolchain_is_complete first for the error of that case. */
bool cp_guard_in_libraries(const CpToolchain *toolchain, const char *directory);
/* True when the open directory is the one that the last check of this file
 * examined. The path can have another directory since then. */
bool cp_guard_opened(const CpDirRef *directory);

#endif
