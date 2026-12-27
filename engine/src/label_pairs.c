#include "label_pairs.h"
#include "index_sort.h"
#include "text.h"

void cp_pairs_start(CpLabelPairs *work)
{
    cp_zero_bytes(work->names, sizeof work->names);
    cp_zero_bytes(work->choices, sizeof work->choices);
    work->count = 0U;
}

static uint64_t hash_name(const char *name)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, name);
    return hash;
}

static bool has_rule(const CpSnapshot *s, const CpSnapFinding *finding)
{
    const char *rule = cp_snap_text(s, finding->rule);
    return (bool)(finding->items.count == 2U
                  && (cp_text_is(rule, "same_local_global_label")
                      || cp_text_is(rule, "same_local_global_power")));
}

/* The global label at the place of this item, or 0. */
static uint64_t find_global(const CpNetSheet *x, const CpSnapItem *item)
{
    for (size_t at = cp_net_near(x->places, item, 0U); at < x->places->count;
         at = cp_net_near(x->places, item, at + 1U)) {
        const size_t node = x->places->spots[x->places->order[at]].node;
        if (cp_net_kind(x, node) == (unsigned)CP_NET_GLOBALS) {
            return hash_name(cp_rv_word(x->map, cp_net_item(x, node)->name));
        }
    }
    return 0U;
}

/* The first object is the global one, and the finding has its sheet. */
void cp_pairs_find(CpLabelPairs *work, const CpNetSheet *x)
{
    const CpSnapshot *s = x->s;
    const char *path = cp_snap_text(s, s->sheets[x->sheet].path);
    for (size_t i = 0U; i < s->finding_count; ++i) {
        const CpSnapFinding *finding = &s->findings[i];
        if (has_rule(s, finding)
            && cp_text_is(cp_snap_text(s, finding->sheet), path)) {
            work->names[i] = find_global(x, &s->items[finding->items.start]);
        }
    }
}

static int order_name(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpLabelPairs *w = context;
    if (w->names[left] == w->names[right]) {
        return cp_net_by_number((int64_t)left, (int64_t)right);
    }
    return w->names[left] < w->names[right] ? -1 : 1;
}

void cp_pairs_join(CpLabelPairs *work, const CpSnapshot *snapshot)
{
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        if (work->names[i] != 0U) {
            work->order[work->count] = i;
            work->count++;
        }
    }
    cp_index_sort(work->order, work->count, order_name, work);
}

static size_t find_name(const CpLabelPairs *w, uint64_t name)
{
    size_t low = 0U;
    size_t high = w->count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const bool before = (bool)(w->names[w->order[middle]] < name);
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    return low < w->count && w->names[w->order[low]] == name ? low : w->count;
}

static bool is_before(const CpLabelChoice *own, size_t sheet, // NOLINT(bugprone-easily-swappable-parameters)
                      const CpRvItem *item)
{
    if (sheet != own->sheet) {
        return (bool)(sheet < own->sheet);
    }
    return item->y == own->y ? (bool)(item->x < own->x)
                             : (bool)(item->y < own->y);
}

static void note_label(CpLabelChoice *own, const CpNetSheet *x, size_t node)
{
    const CpRvItem *item = cp_net_item(x, node);
    const char *uuid = cp_net_uuid(x, node);
    own->missing = (bool)(own->missing || uuid[0] == '\0');
    if (own->found && !is_before(own, x->sheet, item)) {
        return;
    }
    own->found = true;
    own->sheet = x->sheet;
    own->x = item->x;
    own->y = item->y;
    own->uuid[0] = '\0';
    (void)cp_copy(own->uuid, sizeof own->uuid, uuid);
}

static void choose(CpLabelPairs *w, const CpNetSheet *x, size_t node)
{
    const unsigned kind = cp_net_kind(x, node);
    const CpRvItem *item = cp_net_item(x, node);
    const bool power = (bool)(cp_net_is_pin(node)
                              && cp_net_pin(x, node)->names_net);
    if (!power && (kind & (unsigned)(CP_NET_LOCALS | CP_NET_GLOBALS)) == 0U) {
        return;
    }
    const size_t at = find_name(w, hash_name(cp_rv_word(x->map,
        power ? cp_net_pin(x, node)->net_name : item->name)));
    if (at == w->count) {
        return;
    }
    const bool local = power ? item->power_local
                             : (bool)(kind == (unsigned)CP_NET_LOCALS);
    CpLabelChoice *own = &w->choices[at][local ? 1U : 0U];
    own->power = (bool)(own->power || power);
    if (!power) {
        note_label(own, x, node);
    }
}

void cp_pairs_choose(CpLabelPairs *work, const CpNetSheet *x)
{
    for (size_t node = cp_net_first(x); work->count > 0U
         && node < cp_net_limit(x); node = cp_net_next(x, node)) {
        choose(work, x, node);
    }
}

void cp_pairs_finish(const CpLabelPairs *work, CpSnapshot *snapshot)
{
    for (size_t i = 0U; i < 2U * work->count; ++i) {
        const size_t index = work->order[i / 2U];
        const size_t at = find_name(work, work->names[index]);
        const CpLabelChoice *own = &work->choices[at][i % 2U];
        CpSnapFinding *finding = &snapshot->findings[index];
        CpSnapItem *item = &snapshot->items[finding->items.start + (i % 2U)];
        if (own->found && own->missing && !own->power) {
            item->uuid = cp_snap_store(snapshot, own->uuid);
            item->x = own->x;
            item->y = own->y;
            finding->sheet = i % 2U == 0U ? snapshot->sheets[own->sheet].path
                                          : finding->sheet;
        }
    }
}
