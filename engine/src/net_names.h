#ifndef COPPERLINE_NET_NAMES_H
#define COPPERLINE_NET_NAMES_H

#include <stdbool.h>
#include <stddef.h>
#include "drawings_map.h"
#include "snapshot.h"

/* The objects of one net are next to each other in the order, and those with
 * one name too. Each member is a place in the order: the start of the net, the
 * place after its end, the first object with this name, and the first object
 * after those with this name. */
typedef struct {
    size_t start;
    size_t end;
    size_t first;
    size_t next;
} CpNetName;

/* A finding of KiCad, with the places of its two names. */
typedef struct {
    size_t finding;
    size_t first;
    size_t other;
    bool excluded;
} CpNetPair;

/* A net with more than two names. KiCad reports the first name with one other
 * name, and it takes another one in each run. So the names come from the sheet
 * file: one finding for the first name with each other name. Then a new name on
 * the net is a new finding, and the same files give the same findings. The time
 * is that of a sort of the names and the findings. */
typedef struct {
    CpRvMap map;
    size_t order[CP_RV_MAX_DRIVERS];
    size_t count;
    CpNetName names[CP_RV_MAX_DRIVERS];
    /* The places in the order, by the UUID and by the position. The second
     * list has only the objects without a UUID. */
    size_t by_uuid[CP_RV_MAX_DRIVERS];
    size_t by_place[CP_RV_MAX_DRIVERS];
    size_t place_count;
    CpNetPair pairs[CP_SNAP_MAX_FINDINGS];
    size_t pair_order[CP_SNAP_MAX_FINDINGS];
    size_t pair_count;
    bool gone[CP_SNAP_MAX_FINDINGS];
    char text[(3 * CP_RV_TEXT_CAP) + 128];
} CpNetNames;

/* True for a finding of this rule on the sheet with this instance path. */
bool cp_net_names_has(const CpSnapshot *snapshot, const char *sheet);
/* Settle the findings of one sheet. names->map has the file of the sheet. A net
 * that the map does not have with both names keeps the finding of KiCad. */
void cp_net_names_settle(CpNetNames *names, CpSnapshot *snapshot,
                         const char *sheet);

#endif
