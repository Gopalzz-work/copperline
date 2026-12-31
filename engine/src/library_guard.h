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
/* The answer for a command that does not use KiCad and cp_toolchain_search: true
 * only when directory is in the libraries of an installation of the list. The list
 * can be incomplete or empty, and a library that cannot be examined gives false. */
bool cp_guard_in_known_libraries(const CpToolchain *toolchain,
                                 const char *directory);
/* Ask one of these two before KiCad starts. False with an error if the search was
 * not complete, or if the directory can be in the libraries of an installation.
 * The first one is for a private directory of Copperline. The second one is for
 * the directories that KiCad and Copperline use for temporary files now. Without
 * such a directory, it is true, and the start of KiCad then fails. */
bool cp_guard_private(const CpToolchain *toolchain, const char *directory,
                      CpError *error);
bool cp_guard_temporary(const CpToolchain *toolchain, CpError *error);
/* True when the open directory is the one that the last check of this file
 * examined. The path can have another directory since then. */
bool cp_guard_opened(const CpDirRef *directory);

#endif
