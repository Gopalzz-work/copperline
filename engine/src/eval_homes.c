#include "eval.h"
#include "text.h"

/* Find the net of a side that continues a net of the baseline. The pins that a
 * side moved away are then the pins on its other nets. */

/* The pins of one net of the baseline that are on one net of the side. */
typedef struct {
    size_t start;
    size_t end;
    size_t size;
    /* The net has the name of the net of the baseline. */
    bool named;
    /* No pin of the net is from another net of the baseline. */
    bool pure;
} Fragment;

/* The best fragment for each rule. count is the number of equal ones. */
typedef struct {
    Fragment best;
    size_t size;
    size_t count;
} Choice;

/* Mark the net of the side that starts at this place, if it has pins of two
 * nets of the baseline. Return the place after the net. */
static size_t mark_mixed(CpEvalPinWork *w, CpEvalRevisionId side, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpEvalRow *first = NULL;
    const uint64_t net = w->rows[w->order[start]].net[side];
    bool mixed = false;
    size_t end = start;
    for (; end < w->row_count
         && w->rows[w->order[end]].net[side] == net; ++end) {
        const CpEvalRow *row = &w->rows[w->order[end]];
        if (row->present[side] && row->present[CP_REV_BASELINE]) {
            first = first == NULL ? row : first;
            mixed = (bool)(mixed || first->net[CP_REV_BASELINE]
                                        != row->net[CP_REV_BASELINE]);
        }
    }
    for (size_t i = start; i < end; ++i) {
        w->rows[w->order[i]].mixed[side] = mixed;
    }
    return end;
}

static Fragment read_fragment(const CpEvalPinWork *w, CpEvalRevisionId side, // NOLINT(bugprone-easily-swappable-parameters)
                              size_t start)
{
    const CpEvalRow *first = &w->rows[w->order[start]];
    Fragment f = {start, start, 0U, false, (bool)!first->mixed[side]};
    for (; f.end < w->row_count; ++f.end) {
        const CpEvalRow *row = &w->rows[w->order[f.end]];
        if (row->net[CP_REV_BASELINE] != first->net[CP_REV_BASELINE]
            || row->net[side] != first->net[side]) {
            break;
        }
        f.size++;
    }
    f.named = (bool)(first->name[side] != 0U
                     && first->name[side] == first->name[CP_REV_BASELINE]);
    return f;
}

static void consider(Choice choices[3], const Fragment *f)
{
    const bool good[3] = {f->named, true, f->pure};
    for (size_t i = 0U; i < 3U; ++i) {
        const size_t size = i == 1U ? f->size : 1U;
        if (good[i] && size > choices[i].size) {
            choices[i].best = *f;
            choices[i].size = size;
            choices[i].count = 1U;
        } else if (good[i] && size == choices[i].size) {
            choices[i].count++;
        }
    }
}

/* The name decides. Without a name, a large net is better than a small one.
 * With two equal ones, a net without other pins is better. */
static const Fragment *choose(const Choice choices[3])
{
    for (size_t i = 0U; i < 3U; ++i) {
        if (choices[i].count == 1U) {
            return &choices[i].best;
        }
    }
    return NULL;
}

/* The net of the baseline that starts at this place. Return the place after
 * it. */
static size_t find_home(CpEvalPinWork *w, CpEvalRevisionId side, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint64_t net = w->rows[w->order[start]].net[CP_REV_BASELINE];
    Choice choices[3];
    size_t at = start;
    cp_zero_bytes(choices, sizeof choices);
    while (at < w->row_count
           && w->rows[w->order[at]].net[CP_REV_BASELINE] == net) {
        const Fragment f = read_fragment(w, side, at);
        const CpEvalRow *row = &w->rows[w->order[at]];
        if (row->present[CP_REV_BASELINE] && row->present[side]) {
            consider(choices, &f);
        }
        at = f.end;
    }
    const Fragment *home = choose(choices);
    for (size_t i = start; i < at && home != NULL; ++i) {
        CpEvalRow *row = &w->rows[w->order[i]];
        const bool known = (bool)(row->present[CP_REV_BASELINE]
                                  && row->present[side]);
        row->home[side] = (bool)(known && i >= home->start && i < home->end);
        row->away[side] = (bool)(known && !row->home[side]);
    }
    return at;
}

void cp_eval_find_homes(CpEvalPinWork *w, CpEvalRevisionId side)
{
    size_t at = 0U;
    if (w == NULL || side == CP_REV_BASELINE || side >= CP_REV_COUNT) {
        return;
    }
    cp_eval_sort_rows(w, side, CP_REV_BASELINE);
    for (size_t i = 0U; i < w->row_count && at < w->row_count; ++i) {
        at = mark_mixed(w, side, at);
    }
    cp_eval_sort_rows(w, CP_REV_BASELINE, side);
    at = 0U;
    for (size_t i = 0U; i < w->row_count && at < w->row_count; ++i) {
        at = find_home(w, side, at);
    }
}
