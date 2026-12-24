#ifndef COPPERLINE_NET_NAMES_H
#define COPPERLINE_NET_NAMES_H

#include <stdbool.h>
#include <stddef.h>
#include "drawings_map.h"
#include "snapshot.h"

/* A net with more than two names. KiCad reports the first name with one other
 * name, and it takes another one in each run. So the names come from the sheet
 * file: one finding for the first name with each other name. Then a new name on
 * the net is a new finding, and the same files give the same findings. */
typedef struct {
    CpRvMap map;
    size_t order[CP_RV_MAX_DRIVERS];
    size_t count;
    char text[(3 * CP_RV_TEXT_CAP) + 128];
} CpNetNames;

/* True for a finding of this rule on the sheet with this instance path. */
bool cp_net_names_has(const CpSnapshot *snapshot, const char *sheet);
/* Settle the findings of one sheet. names->map has the file of the sheet. A net
 * that the map does not have with both names keeps the finding of KiCad. */
void cp_net_names_settle(CpNetNames *names, CpSnapshot *snapshot,
                         const char *sheet);

#endif
