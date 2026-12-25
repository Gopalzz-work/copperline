#ifndef COPPERLINE_LABEL_PAIRS_H
#define COPPERLINE_LABEL_PAIRS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "net_sheet.h"
#include "snapshot.h"

/* The two objects of same_local_global_label and same_local_global_power.
 *
 * KiCad names the global label and the local label with the lowest UUID for a
 * text. It gives a label without a UUID a random one, so it can name another label
 * in each run. If a label with the text has no UUID, the finding gets the first
 * label of the sheets. A power symbol keeps the choice of KiCad. */
typedef struct {
    bool found;
    /* A label with the text has no UUID in the file. */
    bool missing;
    /* A power symbol has the name too. */
    bool power;
    size_t sheet;
    int64_t x;
    int64_t y;
    char uuid[CP_UUID_CAP];
} CpLabelChoice;

typedef struct {
    /* The hash of the text of each finding, or 0 for another finding. */
    uint64_t names[CP_SNAP_MAX_FINDINGS];
    size_t order[CP_SNAP_MAX_FINDINGS];
    size_t count;
    /* For each place in the order: the global label and the local one. Findings
     * with one text use the first place. */
    CpLabelChoice choices[CP_SNAP_MAX_FINDINGS][2];
} CpLabelPairs;

void cp_pairs_start(CpLabelPairs *work);
/* The first step, for each use of a sheet file. */
void cp_pairs_find(CpLabelPairs *work, const CpNetSheet *x);
void cp_pairs_join(CpLabelPairs *work, const CpSnapshot *snapshot);
/* The second step, for each use of a sheet file. */
void cp_pairs_choose(CpLabelPairs *work, const CpNetSheet *x);
void cp_pairs_finish(const CpLabelPairs *work, CpSnapshot *snapshot);

#endif
