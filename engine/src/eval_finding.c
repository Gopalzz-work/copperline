#include <string.h>
#include "eval.h"
#include "finding_state.h"
#include "text.h"

/* The length of the text before the list of the items, which starts after the
 * last ": ". The first one ends the severity. Return 0 for a text without a
 * list, such as a cut text. A name with this mark gives a longer text, and the
 * pair stays two findings. */
static size_t length_without_items(const char *text)
{
    size_t marks = 0U;
    size_t length = 0U;
    for (size_t at = 0U; at + 1U < (size_t)CP_COMPARE_TEXT_CAP; ++at) {
        if (text[at] == '\0') {
            break;
        }
        if (text[at] == ':' && text[at + 1U] == ' ') {
            marks++;
            length = at;
        }
    }
    return marks > 1U ? length : 0U;
}

static bool same_description(const char *left, const char *right)
{
    const size_t length = length_without_items(left);
    return (bool)(length != 0U && length == length_without_items(right)
                  && memcmp(left, right, length) == 0);
}

/* The description is after the severity. */
static bool is_lost(const char *text)
{
    size_t at = 0U;
    while (text[at] != '\0' && text[at] != ' ') {
        at++;
    }
    return (bool)(text[at] == ' ' && cp_finding_has_reason(&text[at + 1U]));
}

/* KiCad reports a net with two names one time, at any of its labels. The order
 * and the kinds of the labels can be different in the next run of the same
 * files. The two reports are then one finding: the rule, the sheet and both
 * names are equal. For each other rule, the item is the place of the error, and
 * a finding at another item stays a new finding. */
static bool is_same(const CpDifference *found, const CpDifference *fixed)
{
    static const char rule[] = "multiple_net_names";
    return (bool)(found->kind == CP_DIFF_FINDING_NEW
                  && fixed->kind == CP_DIFF_FINDING_FIXED
                  && cp_text_is(found->subject, rule)
                  && cp_text_is(fixed->subject, rule)
                  && cp_text_is(found->path, fixed->path)
                  && !is_lost(found->actual) && !is_lost(fixed->expected)
                  && same_description(found->actual, fixed->expected));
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
