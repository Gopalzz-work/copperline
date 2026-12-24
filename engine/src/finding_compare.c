#include "index_sort.h"
#include "net_members.h"
#include "snapshot_compare.h"
#include "status.h"
#include "text.h"

/* The findings of the electrical rules check. Two findings are the same if the
 * rule, the severity, the sheet instance and the items are equal. The number of
 * findings has no effect. */

typedef struct {
    CpSnapshot *left;
    CpSnapshot *right;
    CpCompareWork *w;
    CpComparison *c;
} Findings;

/* One finding of one side. */
typedef struct {
    const CpSnapshot *s;
    const CpSnapFinding *finding;
} Side;

static int by_coordinate(int64_t left, int64_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

static int compare_position(const CpSnapItem *left, const CpSnapItem *right)
{
    const int order = by_coordinate(left->x, right->x);
    return order != 0 ? order : by_coordinate(left->y, right->y);
}

/* The full texts, because cp_string_compare stops at the length of a path. */
static int compare_text(const char *left, const char *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (i < (size_t)CP_SNAP_TEXT_BYTES && left[i] != '\0'
           && left[i] == right[i]) {
        i++;
    }
    return by_coordinate((int64_t)(unsigned char)left[i],
                         (int64_t)(unsigned char)right[i]);
}

/* Items */

typedef struct {
    const CpSnapshot *s;
    const size_t *owner;
} ItemOrder;

static int order_item(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const ItemOrder *o = context;
    const CpSnapItem *a = &o->s->items[left];
    const CpSnapItem *b = &o->s->items[right];
    int order = by_coordinate((int64_t)o->owner[left],
                              (int64_t)o->owner[right]);
    if (order == 0) {
        order = compare_text(cp_snap_text(o->s, a->uuid),
                             cp_snap_text(o->s, b->uuid));
    }
    order = order != 0 ? order : compare_position(a, b);
    order = order != 0 ? order
        : compare_text(cp_snap_text(o->s, a->text),
                       cp_snap_text(o->s, b->text));
    return order != 0 ? order : by_coordinate((int64_t)left, (int64_t)right);
}

/* Sort the items inside each finding. KiCad gives them in the order in which it
 * found them. */
static void settle_items(CpSnapshot *s, CpCompareWork *w)
{
    for (size_t i = 0U; i < s->finding_count; ++i) {
        const CpSnapRange *range = &s->findings[i].items;
        for (size_t k = 0U; k < range->count; ++k) {
            w->item_owner[range->start + k] = i;
        }
    }
    const ItemOrder order = {s, w->item_owner};
    cp_index_order(w->item_order, s->item_count, order_item, &order);
    for (size_t i = 0U; i < s->item_count; ++i) {
        w->items[i] = s->items[w->item_order[i]];
    }
    for (size_t i = 0U; i < s->item_count; ++i) {
        s->items[i] = w->items[i];
    }
}

/* Findings */

static int compare_store(const Side *left, CpSnapText a, const Side *right, // NOLINT(bugprone-easily-swappable-parameters)
                         CpSnapText b)
{
    return compare_text(cp_snap_text(left->s, a), cp_snap_text(right->s, b));
}

static const CpSnapItem *item_at(const Side *side, size_t index)
{
    return &side->s->items[side->finding->items.start + index];
}

/* The texts of the items are only a part of the identity if Copperline wrote them.
 * They have the type of a pin and the text of a label. */
static int compare_members(const Side *left, const Side *right)
{
    int order = 0;
    if (!cp_members_has_rule(cp_snap_text(left->s, left->finding->rule))) {
        return 0;
    }
    for (size_t i = 0U; order == 0 && i < left->finding->items.count; ++i) {
        order = compare_store(left, item_at(left, i)->text, right,
                              item_at(right, i)->text);
    }
    return order;
}

/* Without the positions, two findings can be equal although an item moved. */
static int compare_identity(const Side *left, const Side *right)
{
    int order = compare_store(left, left->finding->rule, right,
                              right->finding->rule);
    if (order == 0) {
        order = compare_store(left, left->finding->sheet, right,
                              right->finding->sheet);
    }
    if (order == 0) {
        order = compare_store(left, left->finding->severity, right,
                              right->finding->severity);
    }
    if (order == 0) {
        order = by_coordinate((int64_t)left->finding->items.count,
                              (int64_t)right->finding->items.count);
    }
    for (size_t i = 0U; order == 0 && i < left->finding->items.count; ++i) {
        order = compare_store(left, item_at(left, i)->uuid, right,
                              item_at(right, i)->uuid);
    }
    return order != 0 ? order : compare_members(left, right);
}

static int compare_places(const Side *left, const Side *right)
{
    int order = 0;
    for (size_t i = 0U; order == 0 && i < left->finding->items.count; ++i) {
        order = compare_position(item_at(left, i), item_at(right, i));
    }
    return order;
}

static int compare_full(const Side *left, const Side *right)
{
    const int order = compare_identity(left, right);
    return order != 0 ? order : compare_places(left, right);
}

/* What is written for a finding and is not a part of its identity. */
static int compare_rest(const Side *left, const Side *right)
{
    int order = compare_store(left, left->finding->text, right,
                              right->finding->text);
    if (order == 0) {
        order = by_coordinate((int64_t)left->finding->excluded,
                              (int64_t)right->finding->excluded);
    }
    for (size_t i = 0U; order == 0 && i < left->finding->items.count; ++i) {
        order = compare_store(left, item_at(left, i)->text, right,
                              item_at(right, i)->text);
    }
    return order;
}

/* KiCad names a net two times for some rules, and both findings then have all of
 * its members. */
static bool is_repeated(const CpSnapshot *s, const CpSnapFinding *left, // NOLINT(bugprone-easily-swappable-parameters)
                        const CpSnapFinding *right)
{
    const Side a = {s, left};
    const Side b = {s, right};
    return (bool)(cp_members_has_rule(cp_snap_text(s, left->rule))
                  && compare_full(&a, &b) == 0 && compare_rest(&a, &b) == 0);
}

/* Two findings that differ in a written member have a fixed order. KiCad gives
 * equal findings at random, so the index must decide only between copies. */
static int order_finding(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = context;
    const Side a = {s, &s->findings[left]};
    const Side b = {s, &s->findings[right]};
    int order = compare_full(&a, &b);
    order = order != 0 ? order : compare_rest(&a, &b);
    return order != 0 ? order : by_coordinate((int64_t)left, (int64_t)right);
}

void cp_order_findings(CpSnapshot *snapshot, CpCompareWork *work)
{
    if (snapshot == NULL || work == NULL) {
        return;
    }
    settle_items(snapshot, work);
    cp_index_order(work->left_list, snapshot->finding_count, order_finding,
                   snapshot);
    size_t used = 0U;
    size_t count = 0U;
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        const CpSnapFinding *own = &snapshot->findings[work->left_list[i]];
        if (i > 0U && is_repeated(snapshot,
                &snapshot->findings[work->left_list[i - 1U]], own)) {
            continue;
        }
        CpSnapFinding *finding = &work->findings[count];
        *finding = *own;
        count++;
        for (size_t k = 0U; k < finding->items.count; ++k) {
            work->items[used + k] = snapshot->items[finding->items.start + k];
        }
        finding->items.start = used;
        used += finding->items.count;
    }
    for (size_t i = 0U; i < count; ++i) {
        snapshot->findings[i] = work->findings[i];
    }
    for (size_t i = 0U; i < used; ++i) {
        snapshot->items[i] = work->items[i];
    }
    snapshot->finding_count = count;
    snapshot->item_count = used;
}

/* An item without a UUID is known by its position only. */
static bool has_identity(const Side *side)
{
    for (size_t i = 0U; i < side->finding->items.count; ++i) {
        const char *uuid = cp_snap_text(side->s, item_at(side, i)->uuid);
        if (uuid[0] == '\0'
            || cp_text_is(uuid, "00000000-0000-0000-0000-000000000000")) {
            return false;
        }
    }
    return (bool)(side->finding->items.count > 0U);
}

/* Nobody knows if a finding on a net that cannot be followed is the same one. */
static bool is_lost(const Side *side)
{
    return cp_members_is_lost(cp_snap_text(side->s, side->finding->text));
}

/* Find the partners in two sorted lists. The first pass needs equal positions.
 * The second pass takes the rest and accepts a moved item with a UUID. */
static void match_pass(const Findings *f, bool moved)
{
    CpCompareWork *w = f->w;
    size_t i = 0U;
    size_t k = 0U;
    while (i < f->left->finding_count && k < f->right->finding_count) {
        const size_t left = w->left_list[i];
        const size_t right = w->right_list[k];
        if (w->left_found[left] || w->right_class[right] != CP_FINDING_NEW) {
            i += w->left_found[left] ? 1U : 0U;
            k += w->right_class[right] != CP_FINDING_NEW ? 1U : 0U;
            continue;
        }
        const Side a = {f->left, &f->left->findings[left]};
        const Side b = {f->right, &f->right->findings[right]};
        const int order = moved ? compare_identity(&a, &b)
                                : compare_full(&a, &b);
        const bool known = (bool)((!moved || has_identity(&a)) && !is_lost(&a)
                                  && !is_lost(&b));
        if (order == 0 && known) {
            w->left_found[left] = true;
            w->right_class[right] = moved ? CP_FINDING_MOVED
                                          : CP_FINDING_UNCHANGED;
            w->item_owner[right] = left;
        }
        i += order <= 0 ? 1U : 0U;
        k += order >= 0 ? 1U : 0U;
    }
}

/* The rule and the description of each item. */
static void add_difference(const Findings *f, CpDiffKind kind,
                           const Side *side, bool expected)
{
    char items[CP_COMPARE_TEXT_CAP];
    CpText text;
    cp_text_init(&text, items, sizeof items);
    cp_text_add(&text, cp_snap_text(side->s, side->finding->severity));
    cp_text_add(&text, ": ");
    cp_text_add(&text, cp_snap_text(side->s, side->finding->text));
    for (size_t i = 0U; i < side->finding->items.count; ++i) {
        cp_text_add(&text, i == 0U ? ": " : "; ");
        cp_text_add(&text, cp_snap_text(side->s, item_at(side, i)->text));
    }
    CpDifference *item = cp_compare_add(f->c, kind,
        cp_snap_text(side->s, side->finding->rule), expected ? items : NULL,
        expected ? NULL : items);
    (void)cp_copy(item->path, sizeof item->path,
                  cp_snap_text(side->s, side->finding->sheet));
}

static void classify(const Findings *f, size_t right)
{
    CpCompareWork *w = f->w;
    const Side side = {f->right, &f->right->findings[right]};
    const bool known = (bool)(w->right_class[right] != CP_FINDING_NEW);
    const bool before = (bool)(known
        && f->left->findings[w->item_owner[right]].excluded);
    f->c->compared[CP_PART_FINDINGS]++;
    if (side.finding->excluded) {
        w->right_class[right] = CP_FINDING_EXCLUDED;
        if (!before) {
            add_difference(f, CP_DIFF_EXCLUSION_ADDED, &side, false);
        }
    } else if (!known) {
        add_difference(f, CP_DIFF_FINDING_NEW, &side, false);
    } else if (before) {
        add_difference(f, CP_DIFF_EXCLUSION_REMOVED, &side, false);
    }
    f->c->classes[w->right_class[right]]++;
}

/* Ignored rules. An ignored rule hides its findings. */

static bool is_ignored(const CpSnapshot *s, const char *key)
{
    for (size_t i = 0U; i < s->ignored_count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->ignored[i]), key)) {
            return true;
        }
    }
    return false;
}

static void compare_ignored(const Findings *f)
{
    for (size_t i = 0U; i < f->right->ignored_count; ++i) {
        const char *key = cp_snap_text(f->right, f->right->ignored[i]);
        if (!is_ignored(f->left, key)) {
            (void)cp_compare_add(f->c, CP_DIFF_RULE_IGNORED, key, "active",
                                 "ignored");
        }
    }
    for (size_t i = 0U; i < f->left->ignored_count; ++i) {
        const char *key = cp_snap_text(f->left, f->left->ignored[i]);
        if (!is_ignored(f->right, key)) {
            (void)cp_compare_add(f->c, CP_DIFF_RULE_ACTIVE, key, "ignored",
                                 "active");
        }
    }
}

/* Settings. A setting can hide a finding, and the report of KiCad does not name
 * the pin map or the grid. */

static const char *setting_value(const CpSnapshot *s, const char *name)
{
    for (size_t i = 0U; i < s->setting_count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->settings[i].name), name)) {
            return cp_snap_text(s, s->settings[i].value);
        }
    }
    return "default";
}

/* True when the list of ignored rules already shows this change. */
static bool is_reported(const Findings *f, const char *name)
{
    static const char group[] = "rule_severities.";
    size_t at = 0U;
    while (group[at] != '\0' && name[at] == group[at]) {
        at++;
    }
    return (bool)(group[at] == '\0'
                  && is_ignored(f->left, &name[at])
                      != is_ignored(f->right, &name[at]));
}

static void compare_settings(const Findings *f)
{
    for (size_t i = 0U; i < f->right->setting_count; ++i) {
        const char *name = cp_snap_text(f->right, f->right->settings[i].name);
        const char *before = setting_value(f->left, name);
        const char *after = cp_snap_text(f->right, f->right->settings[i].value);
        if (!cp_text_is(before, after) && !is_reported(f, name)) {
            (void)cp_compare_add(f->c, CP_DIFF_RULE_SETTING, name, before,
                                 after);
        }
    }
    for (size_t i = 0U; i < f->left->setting_count; ++i) {
        const char *name = cp_snap_text(f->left, f->left->settings[i].name);
        if (cp_text_is(setting_value(f->right, name), "default")
            && !is_reported(f, name)) {
            (void)cp_compare_add(f->c, CP_DIFF_RULE_SETTING, name,
                cp_snap_text(f->left, f->left->settings[i].value), "default");
        }
    }
}

void cp_compare_findings(CpSnapshot *expected, CpSnapshot *actual,
                         CpCompareWork *work, CpComparison *comparison)
{
    if (expected == NULL || actual == NULL || work == NULL
        || comparison == NULL) {
        return;
    }
    const Findings f = {expected, actual, work, comparison};
    settle_items(expected, work);
    settle_items(actual, work);
    cp_index_order(work->left_list, expected->finding_count, order_finding,
                   expected);
    cp_index_order(work->right_list, actual->finding_count, order_finding,
                   actual);
    for (size_t i = 0U; i < expected->finding_count; ++i) {
        work->left_found[i] = false;
    }
    for (size_t i = 0U; i < actual->finding_count; ++i) {
        work->right_class[i] = CP_FINDING_NEW;
        work->item_owner[i] = 0U;
    }
    match_pass(&f, false);
    match_pass(&f, true);
    for (size_t i = 0U; i < actual->finding_count; ++i) {
        classify(&f, work->right_list[i]);
    }
    for (size_t i = 0U; i < expected->finding_count; ++i) {
        const size_t left = work->left_list[i];
        if (!work->left_found[left]) {
            const Side side = {expected, &expected->findings[left]};
            add_difference(&f, CP_DIFF_FINDING_FIXED, &side, true);
            comparison->classes[CP_FINDING_FIXED]++;
        }
    }
    compare_ignored(&f);
    compare_settings(&f);
}
