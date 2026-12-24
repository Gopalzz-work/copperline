#include "net_names.h"
#include "index_sort.h"
#include "status.h"
#include "text.h"

typedef struct {
    CpNetNames *w;
    CpSnapshot *s;
    const char *sheet;
} Names;

static int by_number(int64_t left, int64_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

/* A new save can give an object without a UUID a random one, so the UUID is
 * not a part of the order. */
static int order_driver(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    (void)context;
    const CpRvDriver a = cp_rv_driver(left);
    const CpRvDriver b = cp_rv_driver(right);
    int order = by_number((int64_t)a.group, (int64_t)b.group);
    order = order != 0 ? order : cp_string_compare(a.name, b.name);
    order = order != 0 ? order : by_number(a.x, b.x);
    order = order != 0 ? order : by_number(a.y, b.y);
    order = order != 0 ? order : by_number((int64_t)a.kind, (int64_t)b.kind);
    order = order != 0 ? order : by_number((int64_t)a.own_name,
                                           (int64_t)b.own_name);
    return order != 0 ? order : by_number((int64_t)left, (int64_t)right);
}

static CpRvDriver driver_at(const Names *n, size_t at)
{
    return cp_rv_driver(n->w->order[at]);
}

/* KiCad prefers a global label, a power symbol, a hidden power input of a part,
 * a label and a port, in this order. */
static unsigned rank(const CpRvDriver *driver)
{
    switch (driver->kind) {
    case CP_RV_GLOBAL:
        return 0U;
    case CP_RV_SYMBOL:
        return driver->own_name ? 2U : 1U;
    case CP_RV_LABEL:
        return 3U;
    default:
        return 4U;
    }
}

/* Lists */

static int order_uuid(const void *context, size_t left, size_t right)
{
    const Names *n = context;
    const int order = cp_string_compare(driver_at(n, left).uuid,
                                        driver_at(n, right).uuid);
    return order != 0 ? order : by_number((int64_t)left, (int64_t)right);
}

static int order_place(const void *context, size_t left, size_t right)
{
    const Names *n = context;
    const CpRvDriver a = driver_at(n, left);
    const CpRvDriver b = driver_at(n, right);
    int order = by_number(a.x, b.x);
    order = order != 0 ? order : by_number(a.y, b.y);
    order = order != 0 ? order : by_number((int64_t)rank(&a), (int64_t)rank(&b));
    return order != 0 ? order : by_number((int64_t)left, (int64_t)right);
}

static void list_names(const Names *n)
{
    CpNetNames *w = n->w;
    for (size_t i = 0U; i < w->count; ++i) {
        const bool net = (bool)(i > 0U && driver_at(n, i - 1U).group
                                              == driver_at(n, i).group);
        const bool name = (bool)(net
            && cp_string_compare(driver_at(n, i - 1U).name,
                                 driver_at(n, i).name) == 0);
        w->names[i].start = net ? w->names[i - 1U].start : i;
        w->names[i].first = name ? w->names[i - 1U].first : i;
    }
    for (size_t i = w->count; i > 0U; --i) {
        CpNetName *own = &w->names[i - 1U];
        const CpNetName *after = i < w->count ? &w->names[i] : NULL;
        own->end = after != NULL && after->start == own->start ? after->end : i;
        own->next = after != NULL && after->first == own->first ? after->next
                                                                : i;
    }
}

static void list_places(const Names *n)
{
    CpNetNames *w = n->w;
    cp_index_order(w->by_uuid, w->count, order_uuid, n);
    w->place_count = 0U;
    /* The empty text is the first one. */
    while (w->place_count < w->count
           && driver_at(n, w->by_uuid[w->place_count]).uuid[0] == '\0') {
        w->by_place[w->place_count] = w->by_uuid[w->place_count];
        w->place_count++;
    }
    cp_index_sort(w->by_place, w->place_count, order_place, n);
}

/* The first entry of by_place that is not before this place. */
static size_t place_from(const Names *n, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t low = 0U;
    size_t high = n->w->place_count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const CpRvDriver driver = driver_at(n, n->w->by_place[middle]);
        const bool before = (bool)(driver.x < x
                                   || (driver.x == x && driver.y < y));
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    return low;
}

/* The first entry at or after this one that is near the item. KiCad writes a
 * position with the resolution of 100 nm. Each step goes to a later entry. */
static size_t next_near(const Names *n, const CpSnapItem *item, size_t start)
{
    enum { DISTANCE = 99 };
    size_t at = start;
    while (at < n->w->place_count) {
        const CpRvDriver driver = driver_at(n, n->w->by_place[at]);
        if (driver.x > item->x + DISTANCE) {
            return n->w->place_count;
        }
        if (driver.x < item->x - DISTANCE) {
            at = place_from(n, item->x - DISTANCE, item->y - DISTANCE);
        } else if (driver.y < item->y - DISTANCE) {
            at = place_from(n, driver.x, item->y - DISTANCE);
        } else if (driver.y > item->y + DISTANCE) {
            at = place_from(n, driver.x + 1, item->y - DISTANCE);
        } else {
            return at;
        }
    }
    return at;
}

/* A pin and a label without a UUID are known by their position only. The first of
 * the objects at one position is sufficient: KiCad would take it as the first
 * name of the net. */
static size_t find_place(const Names *n, const CpSnapItem *item)
{
    const CpNetNames *w = n->w;
    size_t found = w->count;
    unsigned best = 0U;
    for (size_t at = next_near(n, item, 0U); at < w->place_count;
         at = next_near(n, item, at)) {
        const size_t place = w->by_place[at];
        const CpRvDriver driver = driver_at(n, place);
        const unsigned own = rank(&driver);
        if (found == w->count || own < best || (own == best && place < found)) {
            found = place;
            best = own;
        }
        at = place_from(n, driver.x, driver.y + 1);
    }
    return found;
}

/* The place in the order of the object that KiCad names, or the number of
 * names. */
static size_t find_item(const Names *n, const CpSnapItem *item)
{
    const char *uuid = cp_snap_text(n->s, item->uuid);
    size_t low = 0U;
    size_t high = n->w->count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const bool before = (bool)(cp_string_compare(
            driver_at(n, n->w->by_uuid[middle]).uuid, uuid) < 0);
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    if (uuid[0] != '\0' && low < n->w->count
        && cp_text_is(driver_at(n, n->w->by_uuid[low]).uuid, uuid)) {
        return n->w->by_uuid[low];
    }
    return find_place(n, item);
}

static bool is_here(const CpSnapshot *s, const CpSnapFinding *finding,
                    const char *sheet)
{
    return (bool)(cp_text_is(cp_snap_text(s, finding->rule),
                             "multiple_net_names")
                  && cp_text_is(cp_snap_text(s, finding->sheet), sheet)
                  && finding->items.count == 2U);
}

/* False when KiCad has only one finding for the net: it has two names, and each
 * one is there one time. The other name is necessary only for an excluded pair.
 * It is the first name when the two objects are at one position. */
static bool read_pair(const Names *n, const CpSnapFinding *finding,
                      CpNetPair *pair)
{
    const CpNetNames *w = n->w;
    const CpSnapItem *items = &n->s->items[finding->items.start];
    const size_t first = find_item(n, &items[0]);
    const size_t other = find_item(n, &items[1]);
    if (first >= w->count || other >= w->count
        || w->names[first].start != w->names[other].start) {
        return false;
    }
    pair->first = w->names[first].first;
    pair->other = w->names[other].first;
    pair->excluded = finding->excluded;
    return (bool)((pair->first != pair->other || !pair->excluded)
                  && w->names[first].end - w->names[first].start > 2U);
}

/* Findings */

static void add_text(CpText *text, const CpRvDriver *driver)
{
    static const char *const words[] = {"Global Label '", "Power symbol '",
        "Hidden power pin '", "Label '", "Hierarchical Label '"};
    cp_text_add(text, words[rank(driver)]);
    cp_text_add(text, driver->name);
    cp_text_char(text, '\'');
}

static void set_item(const Names *n, CpSnapItem *item, size_t at)
{
    const CpRvDriver driver = driver_at(n, at);
    CpText text;
    cp_text_init(&text, n->w->text, sizeof n->w->text);
    add_text(&text, &driver);
    item->uuid = cp_snap_store(n->s, driver.uuid);
    item->text = cp_snap_store(n->s, n->w->text);
    item->x = driver.x;
    item->y = driver.y;
}

/* The words are those of KiCad. */
static void set_finding(const Names *n, size_t index, size_t first, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t other)
{
    CpSnapFinding *finding = &n->s->findings[index];
    const CpRvDriver used = driver_at(n, first);
    CpText text;
    cp_text_init(&text, n->w->text, sizeof n->w->text);
    cp_text_add(&text, "Both ");
    cp_text_add(&text, used.name);
    cp_text_add(&text, " and ");
    cp_text_add(&text, driver_at(n, other).name);
    cp_text_add(&text, " are attached to the same items; ");
    cp_text_add(&text, used.name);
    cp_text_add(&text, " will be used in the netlist");
    finding->text = cp_snap_store(n->s, n->w->text);
    set_item(n, &n->s->items[finding->items.start], first);
    set_item(n, &n->s->items[finding->items.start + 1U], other);
}

/* The items of a new finding are at the end of the list, as the reader of the
 * report puts them. */
static bool add_finding(const Names *n, size_t from, size_t first, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t other)
{
    CpSnapFinding *finding = cp_snap_add_finding(n->s);
    if (finding == NULL || cp_snap_add_item(n->s) == NULL
        || cp_snap_add_item(n->s) == NULL) {
        return false;
    }
    finding->rule = n->s->findings[from].rule;
    finding->severity = n->s->findings[from].severity;
    finding->sheet = n->s->findings[from].sheet;
    finding->state = n->s->findings[from].state;
    set_finding(n, n->s->finding_count - 1U, first, other);
    return true;
}

/* The items stay without a gap, in the order of the findings. */
static void remove_findings(const Names *n)
{
    CpSnapshot *s = n->s;
    size_t findings = 0U;
    size_t items = 0U;
    for (size_t i = 0U; i < s->finding_count; ++i) {
        CpSnapFinding finding = s->findings[i];
        if (n->w->gone[i]) {
            continue;
        }
        for (size_t k = 0U; k < finding.items.count; ++k) {
            s->items[items + k] = s->items[finding.items.start + k];
        }
        finding.items.start = items;
        items += finding.items.count;
        s->findings[findings] = finding;
        findings++;
    }
    s->finding_count = findings;
    s->item_count = items;
}

/* The pairs with one first name are next to each other, and the excluded ones
 * come first. */
static int order_pair(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpNetNames *w = context;
    const CpNetPair *a = &w->pairs[left];
    const CpNetPair *b = &w->pairs[right];
    int order = by_number((int64_t)a->first, (int64_t)b->first);
    if (order == 0 && a->excluded != b->excluded) {
        order = a->excluded ? -1 : 1;
    }
    order = order != 0 ? order : by_number((int64_t)a->other, (int64_t)b->other);
    return order != 0 ? order : by_number((int64_t)a->finding,
                                          (int64_t)b->finding);
}

static CpNetPair pair_at(const Names *n, size_t at)
{
    return n->w->pairs[n->w->pair_order[at]];
}

/* One finding for each other name of the net. KiCad reports each pair that a
 * person excluded, and another pair of the net only in some runs. So an excluded
 * finding keeps its pair, and each other name gets a finding that is not
 * excluded. A finding that is then not necessary goes away. */
static void settle_net(const Names *n, size_t start, size_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpNetNames *w = n->w;
    const CpNetPair own = pair_at(n, start);
    const CpNetName *net = &w->names[own.first];
    size_t excluded = start;
    size_t next = start;
    while (next < end && pair_at(n, next).excluded) {
        next++;
    }
    const size_t excluded_end = next;
    for (size_t at = net->start; at < net->end; at = w->names[at].next) {
        while (excluded < excluded_end && pair_at(n, excluded).other < at) {
            excluded++;
        }
        if (at == own.first || (excluded < excluded_end
                                && pair_at(n, excluded).other == at)) {
            continue;
        }
        if (next < end) {
            set_finding(n, pair_at(n, next).finding, own.first, at);
            next++;
        } else if (!add_finding(n, own.finding, own.first, at)) {
            return;
        }
    }
    for (; next < end; ++next) {
        n->w->gone[pair_at(n, next).finding] = true;
    }
}

static void read_pairs(const Names *n)
{
    CpNetNames *w = n->w;
    const CpSnapshot *s = n->s;
    w->pair_count = 0U;
    for (size_t i = 0U; i < s->finding_count; ++i) {
        CpNetPair *pair = &w->pairs[w->pair_count];
        if (!is_here(s, &s->findings[i], n->sheet)
            || !read_pair(n, &s->findings[i], pair)) {
            continue;
        }
        pair->finding = i;
        w->pair_count++;
        if (pair->excluded) {
            set_finding(n, i, pair->first, pair->other);
        }
    }
    cp_index_order(w->pair_order, w->pair_count, order_pair, w);
}

/* Only the findings of KiCad are read. An added finding needs no other step. */
static void settle_lines(const Names *n, CpRvLines lines)
{
    CpNetNames *w = n->w;
    w->count = cp_rv_follow(&w->map, lines);
    cp_index_order(w->order, w->count, order_driver, NULL);
    list_names(n);
    list_places(n);
    read_pairs(n);
    cp_zero_bytes(w->gone, sizeof w->gone);
    for (size_t at = 0U; at < w->pair_count && !n->s->overflow;) {
        size_t end = at + 1U;
        while (end < w->pair_count
               && pair_at(n, end).first == pair_at(n, at).first) {
            end++;
        }
        settle_net(n, at, end);
        at = end;
    }
    remove_findings(n);
}

bool cp_net_names_has(const CpSnapshot *snapshot, const char *sheet)
{
    for (size_t i = 0U; snapshot != NULL && sheet != NULL
                        && i < snapshot->finding_count; ++i) {
        if (is_here(snapshot, &snapshot->findings[i], sheet)) {
            return true;
        }
    }
    return false;
}

void cp_net_names_settle(CpNetNames *names, CpSnapshot *snapshot,
                         const char *sheet)
{
    if (names == NULL || snapshot == NULL || sheet == NULL) {
        return;
    }
    const Names n = {names, snapshot, sheet};
    settle_lines(&n, CP_RV_WIRES);
    settle_lines(&n, CP_RV_BUSES);
}
