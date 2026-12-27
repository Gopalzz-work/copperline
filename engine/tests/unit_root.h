#ifndef COPPERLINE_UNIT_ROOT_H
#define COPPERLINE_UNIT_ROOT_H

#include <stdbool.h>
#include <stddef.h>
#include "../src/platform/platform.h"
#include "../src/text.h"

/* Make a new directory for this run of a test program, in the common directory for temporary
 * files. The name gets the first number that is free. So two runs at the same time on one
 * computer, also from two builds, never have the same directory. The program removes it at
 * its end. */
static inline bool cp_unit_root(char root[CP_PATH_CAP], const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    enum { MOST = 10000 };
    char temporary[CP_PATH_CAP];
    char own[64];
    bool made = false;
    if (!cp_platform_temp_directory(temporary)) {
        return false;
    }
    for (size_t i = 0U; !made && i < (size_t)MOST; ++i) {
        CpText text;
        cp_text_init(&text, own, sizeof own);
        cp_text_add(&text, name);
        cp_text_char(&text, '-');
        cp_text_uint(&text, i);
        /* Windows gives a different error for a directory that is not yet completely removed. */
        made = (bool)(!text.failed && cp_path_join(root, temporary, own)
                      && cp_platform_mkdir(root) == CP_DIR_OK);
    }
    return made;
}

#endif
