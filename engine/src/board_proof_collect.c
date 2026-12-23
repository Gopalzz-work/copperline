#include <string.h>
#include "board_proof.h"
#include "index_sort.h"
#include "text.h"

/* The order of two findings, and then their texts, so equal findings are next
 * to each other. */
static int order_findings(const void *context, size_t left, size_t right)
{
    const CpProofFinding *items = (const CpProofFinding *)context;
    const CpProofFinding *a = &items[left];
    const CpProofFinding *b = &items[right];
    int order = cp_drc_order(a->report, a->finding, b->report, b->finding);
    if (order == 0) {
        order = cp_drc_text_order(a->finding, b->finding);
    }
    if (order == 0 && left != right) {
        order = left < right ? -1 : 1;
    }
    return order;
}

static void sort_list(CpProofList *list, CpProofResult *work)
{
    cp_index_order(work->order, list->count, order_findings, list->items);
    for (size_t i = 0U; i < list->count; ++i) {
        work->scratch[i] = list->items[work->order[i]];
    }
    for (size_t i = 0U; i < list->count; ++i) {
        list->items[i] = work->scratch[i];
    }
}

static void add_finding(CpProofList *list, const CpDrcReport *report,
                        const CpDrcFinding *finding, bool hidden)
{
    if (list->count < (size_t)CP_PROOF_MAX_FINDINGS) {
        CpProofFinding *item = &list->items[list->count];
        item->report = report;
        item->finding = finding;
        item->hidden = hidden;
        item->change = CP_PROOF_NO_COMPARISON;
        list->count++;
    }
}

/* Search in the first count items of a sorted list. A finding that does not
 * block a release does not replace one that does. */
static bool has_finding(const CpProofList *list, size_t count,
                        const CpDrcReport *report, const CpDrcFinding *finding)
{
    size_t low = 0U;
    size_t high = count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        const int order = cp_drc_order(list->items[middle].report,
            list->items[middle].finding, report, finding);
        if (order < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    const bool blocks = cp_drc_blocks(finding);
    bool found = false;
    while (!found && low < count
           && cp_drc_order(list->items[low].report, list->items[low].finding,
                           report, finding) == 0) {
        found = (bool)(!blocks || cp_drc_blocks(list->items[low].finding));
        low++;
    }
    return found;
}

/* The copy of a filled area has the UUID of its zone. A distance between the two
 * is not a defect. Other checks can name the two for one defect of the zone, for
 * example a narrow connection. */
static bool is_self(const CpDrcReport *report, const CpDrcFinding *finding)
{
    const CpDrcItem *items = &report->items[finding->first_item];
    bool same = (bool)(finding->item_count > 1U
        && cp_text_is(cp_drc_key(report, finding->check), "clearance"));
    for (size_t i = 1U; same && i < finding->item_count; ++i) {
        same = (bool)(memcmp(items[0].id, items[i].id, sizeof items[0].id) == 0);
    }
    return same;
}

/* A few checks only use this search, and each has a short list. The findings of
 * the rules that Copperline adds do not count. */
static size_t count_same(const CpDrcReport *report, const CpDrcReport *other,
                         const CpDrcFinding *finding)
{
    size_t count = 0U;
    for (size_t i = 0U; i < report->count; ++i) {
        if (!report->findings[i].canary
            && cp_drc_order(report, &report->findings[i], other, finding) == 0) {
            count++;
        }
    }
    return count;
}

/* A rule with only a severity use hides nothing by its limit. The second and
 * the third check have the same board, so the difference between their reports
 * is the effect of the severities, not of the copied areas. A zone and its copy
 * have the same UUID, and an object can break two assertions, so the number of
 * the findings counts. */
static bool is_hidden(const CpProofReports *reports, const CpDrcReport *report,
                      const CpDrcFinding *finding)
{
    const CpDrcCheck *check = cp_drc_check_at(finding->check);
    if (finding->canary || check == NULL || is_self(report, finding)) {
        return false;
    }
    if (check->rule == CP_DRC_RULE_SEVERITY) {
        return (bool)(report == reports->strictest && reports->limits != NULL
                      && count_same(reports->limits, report, finding)
                             < count_same(report, report, finding));
    }
    return (bool)(check->rule == CP_DRC_RULE_LIMIT);
}

/* The filled areas and their copies give the same finding more than one time.
 * Keep one hidden finding for each check and set of objects, and the one that
 * blocks a release if the severities are different. */
static void join_hidden(CpProofList *list)
{
    size_t kept = 0U;
    for (size_t i = 0U; i < list->count; ++i) {
        const CpProofFinding item = list->items[i];
        CpProofFinding *last = kept == 0U ? NULL : &list->items[kept - 1U];
        if (last == NULL || !item.hidden || !last->hidden
            || cp_drc_order(last->report, last->finding,
                            item.report, item.finding) != 0) {
            list->items[kept] = item;
            kept++;
        } else if (!cp_drc_blocks(last->finding)) {
            *last = item;
        } else {
            /* The list has this finding. */
        }
    }
    list->count = kept;
}

static void add_hidden(const CpProofReports *reports, const CpDrcReport *report,
                       CpProofList *list, CpProofResult *work)
{
    const size_t known = list->count;
    if (report == NULL) {
        return;
    }
    for (size_t i = 0U; i < report->count; ++i) {
        const CpDrcFinding *finding = &report->findings[i];
        if (is_hidden(reports, report, finding)
            && !has_finding(list, known, report, finding)) {
            add_finding(list, report, finding, true);
        }
    }
    sort_list(list, work);
    join_hidden(list);
}

void cp_proof_collect(const CpProofReports *reports, CpProofList *list,
                      CpProofResult *work)
{
    list->count = 0U;
    for (size_t i = 0U; i < reports->saved->count; ++i) {
        const CpDrcFinding *finding = &reports->saved->findings[i];
        if (!finding->canary) {
            add_finding(list, reports->saved, finding, false);
        }
    }
    sort_list(list, work);
    add_hidden(reports, reports->limits, list, work);
    add_hidden(reports, reports->strictest, list, work);
}

/* Comparison */

static size_t find_check(const CpDrcReport *report, const char *key)
{
    const size_t count = cp_drc_check_count() + report->new_count;
    size_t check = 0U;
    while (check < count && !cp_text_is(key, cp_drc_key(report, check))) {
        check++;
    }
    return check;
}

/* A report without this check has no findings of it. */
static bool report_complete(const CpDrcReport *report, const char *key)
{
    const size_t check = find_check(report, key);
    const CpDrcCheck *known = cp_drc_check_at(check);
    return (bool)(report->rule_fired
                  && (known == NULL || !known->parity || report->parity_fired)
                  && (check == cp_drc_check_count() + report->new_count
                      || (!cp_drc_cut(report, check) && !report->ignored[check])));
}

static bool stricter_complete(const CpDrcReport *report, bool needed,
                              const char *key)
{
    return report == NULL ? (bool)!needed : report_complete(report, key);
}

/* A tuning profile changes the limits of these checks. */
static bool with_profile(const char *key)
{
    return (bool)(cp_text_is(key, "track_width") || cp_text_is(key, "clearance"));
}

/* True if KiCad uses the wrong limit of two for this check. */
static bool class_hides(const CpDrcReport *report, const char *key)
{
    const bool clearance = cp_text_is(key, "clearance");
    return (bool)((report->classes_fired
                   && (clearance || cp_text_is(key, "via_diameter")
                       || cp_text_is(key, "track_width")
                       || cp_text_is(key, "diff_pair_gap_out_of_range")))
                  || (report->pairs_fired && clearance));
}

static bool all_complete(const CpProofReports *reports, const char *key)
{
    const size_t index = cp_drc_check_find(key);
    const CpDrcCheck *check = cp_drc_check_at(index);
    if (!report_complete(reports->saved, key)) {
        return false;
    }
    if (check != NULL && check->rule == CP_DRC_RULE_NONE) {
        return true;
    }
    if (reports->needs.tuning_profile && with_profile(key)
        && cp_proof_profile_off(reports->saved)) {
        return false;
    }
    if (reports->limits != NULL && class_hides(reports->limits, key)) {
        return false;
    }
    return (bool)(!reports->needs.open[index]
        && stricter_complete(reports->limits, reports->needs.limits, key)
        && stricter_complete(reports->strictest, reports->needs.strictest, key));
}

bool cp_proof_with_clearance(const char *key)
{
    static const char *const keys[] = {"shorting_items", "tracks_crossing",
                                       "zones_intersect", "hole_clearance"};
    bool found = false;
    for (size_t i = 0U; i < sizeof keys / sizeof keys[0]; ++i) {
        found = (bool)(found || cp_text_is(key, keys[i]));
    }
    return found;
}

bool cp_proof_complete(const CpProofReports *reports, const char *key)
{
    return (bool)(all_complete(reports, key)
                  && (!cp_proof_with_clearance(key)
                      || all_complete(reports, "clearance")));
}

/* A finding in both lists is the same, also if a list is not complete. */
static void set_change(const CpProofInput *input, CpProofFinding *item,
                       CpProofChange change)
{
    const char *key = cp_drc_key(item->report, item->finding->check);
    const bool one = (bool)(change == CP_PROOF_NEW || change == CP_PROOF_RESOLVED);
    item->change = one && !(cp_proof_complete(&input->reports, key)
                            && cp_proof_complete(&input->baseline, key))
        ? CP_PROOF_UNKNOWN : change;
}

static int order_next(const CpProofList *now, size_t a, const CpProofList *old,
                      size_t b)
{
    if (a == now->count || b == old->count) {
        return a == now->count ? 1 : -1;
    }
    return cp_drc_order(now->items[a].report, now->items[a].finding,
                        old->items[b].report, old->items[b].finding);
}

/* Both lists are sorted, so one pass finds the pairs. Findings with the same
 * check and objects make pairs in the order of their texts. */
static void merge_lists(const CpProofInput *input, CpProofList *now,
                        CpProofList *old)
{
    size_t a = 0U;
    size_t b = 0U;
    while (a < now->count || b < old->count) {
        const int order = order_next(now, a, old, b);
        if (order == 0) {
            const bool same = (bool)(cp_drc_text_order(now->items[a].finding,
                old->items[b].finding) == 0);
            set_change(input, &now->items[a],
                       same ? CP_PROOF_SAME : CP_PROOF_CHANGED);
        } else if (order < 0) {
            set_change(input, &now->items[a], CP_PROOF_NEW);
        } else {
            set_change(input, &old->items[b], CP_PROOF_RESOLVED);
        }
        a += order <= 0 ? 1U : 0U;
        b += order >= 0 ? 1U : 0U;
    }
}

void cp_proof_compare(const CpProofInput *input, CpProofResult *result)
{
    result->compared = (bool)(input->baseline.saved != NULL);
    result->comparison_complete = result->compared;
    result->earlier.count = 0U;
    for (size_t i = 0U; i <= (size_t)CP_PROOF_UNKNOWN; ++i) {
        result->changes[i] = 0U;
    }
    if (!result->compared) {
        return;
    }
    cp_proof_collect(&input->baseline, &result->earlier, result);
    merge_lists(input, &result->findings, &result->earlier);
    for (size_t i = 0U; i < result->findings.count; ++i) {
        result->changes[result->findings.items[i].change]++;
    }
    for (size_t i = 0U; i < result->earlier.count; ++i) {
        const CpProofChange change = result->earlier.items[i].change;
        if (change != CP_PROOF_NO_COMPARISON) {
            result->changes[change]++;
        }
    }
    for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
        const char *key = cp_drc_check_at(i)->key;
        if (cp_drc_mandatory(i) && !(cp_proof_complete(&input->reports, key)
                                     && cp_proof_complete(&input->baseline, key))) {
            result->comparison_complete = false;
        }
    }
}
