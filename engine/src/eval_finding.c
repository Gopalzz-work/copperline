#include "eval.h"
#include "text.h"

/* KiCad reports a net with two names one time, at any of its labels. The label
 * can be another one in the next run of the same files. The two reports are
 * then one finding: the rule, the sheet and both names are equal. For each
 * other rule, the item is the place of the error, and a finding at another item
 * stays a new finding. */
static bool is_same(const CpDifference *found, const CpDifference *fixed)
{
    static const char rule[] = "multiple_net_names";
    return (bool)(found->kind == CP_DIFF_FINDING_NEW
                  && fixed->kind == CP_DIFF_FINDING_FIXED
                  && cp_text_is(found->subject, rule)
                  && cp_text_is(fixed->subject, rule)
                  && cp_text_is(found->path, fixed->path)
                  && cp_text_is(found->actual, fixed->expected));
}

static void remove_item(CpComparison *c, size_t index)
{
    const CpDifference *item = &c->items[index];
    const size_t blocking = item->level == CP_LEVEL_BLOCKING ? 1U : 0U;
    const size_t review = item->level == CP_LEVEL_REVIEW ? 1U : 0U;
    c->classes[item->kind == CP_DIFF_FINDING_NEW ? CP_FINDING_NEW
                                                 : CP_FINDING_FIXED]--;
    c->blocking -= blocking;
    c->review -= review;
    c->count--;
    c->part_differences[CP_PART_FINDINGS]--;
    c->part_blocking[CP_PART_FINDINGS] -= blocking;
    c->part_review[CP_PART_FINDINGS] -= review;
    for (size_t i = index + 1U; i < c->stored; ++i) {
        c->items[i - 1U] = c->items[i];
    }
    c->stored--;
}

/* The place of the earlier finding, or the number of items. */
static size_t find_earlier(const CpComparison *c, const CpDifference *found)
{
    size_t at = 0U;
    while (at < c->stored && !is_same(found, &c->items[at])) {
        at++;
    }
    return at;
}

void cp_eval_pair_findings(CpComparison *c)
{
    size_t at = 0U;
    for (size_t i = 0U; i < (size_t)CP_COMPARE_STORED && c != NULL; ++i) {
        if (at >= c->stored) {
            break;
        }
        const size_t earlier = find_earlier(c, &c->items[at]);
        if (earlier == c->stored) {
            at++;
            continue;
        }
        /* The later place first, so that the other index stays correct. */
        remove_item(c, earlier > at ? earlier : at);
        remove_item(c, earlier > at ? at : earlier);
        at -= earlier < at ? 1U : 0U;
        c->classes[CP_FINDING_MOVED]++;
    }
}
