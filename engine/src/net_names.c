#include "net_names.h"
#include "index_sort.h"
#include "status.h"
#include "text.h"

typedef struct {
    CpNetNames *w;
    CpSnapshot *s;
    const char *sheet;
} Names;

/* The names of one net are next to each other in the order. first is the name
 * that KiCad uses for the net. */
typedef struct {
    size_t start;
    size_t end;
    size_t first;
    size_t other;
} Net;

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
    return order != 0 ? order : by_number((int64_t)left, (int64_t)right);
}

static CpRvDriver driver_at(const Names *n, size_t at)
{
    return cp_rv_driver(n->w->order[at]);
}

/* KiCad prefers a global label, a power symbol, a label and a port, in this
 * order. */
static unsigned rank(CpRvKind kind)
{
    static const CpRvKind kinds[] = {CP_RV_GLOBAL, CP_RV_SYMBOL, CP_RV_LABEL};
    unsigned at = 0U;
    while (at < 3U && kinds[at] != kind) {
        at++;
    }
    return at;
}

/* KiCad writes a position with the resolution of 100 nm. */
static bool is_at(const CpRvDriver *driver, const CpSnapItem *item)
{
    const int64_t dx = driver->x - item->x;
    const int64_t dy = driver->y - item->y;
    return (bool)(dx > -100 && dx < 100 && dy > -100 && dy < 100);
}

/* A pin of a power symbol and a label without a UUID are known by their
 * position only. */
static size_t find_place(const Names *n, const CpSnapItem *item)
{
    size_t found = n->w->count;
    unsigned best = 0U;
    for (size_t i = 0U; i < n->w->count; ++i) {
        const CpRvDriver driver = driver_at(n, i);
        if (driver.uuid[0] == '\0' && is_at(&driver, item)
            && (found == n->w->count || rank(driver.kind) < best)) {
            found = i;
            best = rank(driver.kind);
        }
    }
    return found;
}

/* The place in the order of the object that KiCad names, or the number of
 * names. */
static size_t find_item(const Names *n, const CpSnapItem *item)
{
    const char *uuid = cp_snap_text(n->s, item->uuid);
    for (size_t i = 0U; i < n->w->count && uuid[0] != '\0'; ++i) {
        if (cp_text_is(driver_at(n, i).uuid, uuid)) {
            return i;
        }
    }
    return find_place(n, item);
}

/* True for the first object of the net with this name. */
static bool is_first(const Names *n, const Net *net, size_t at)
{
    return (bool)(at == net->start
                  || cp_string_compare(driver_at(n, at - 1U).name,
                                       driver_at(n, at).name) != 0);
}

static size_t first_of(const Names *n, const Net *net, size_t at)
{
    size_t first = at;
    while (!is_first(n, net, first)) {
        first--;
    }
    return first;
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
 * one is there one time. */
static bool read_net(const Names *n, const CpSnapFinding *finding, Net *net)
{
    const size_t count = n->w->count;
    const CpSnapItem *items = &n->s->items[finding->items.start];
    const size_t first = find_item(n, &items[0]);
    const size_t other = find_item(n, &items[1]);
    if (first >= count || other >= count
        || driver_at(n, first).group != driver_at(n, other).group) {
        return false;
    }
    const size_t group = driver_at(n, first).group;
    net->start = first;
    net->end = first;
    while (net->start > 0U && driver_at(n, net->start - 1U).group == group) {
        net->start--;
    }
    while (net->end < count && driver_at(n, net->end).group == group) {
        net->end++;
    }
    net->first = first_of(n, net, first);
    net->other = first_of(n, net, other);
    return (bool)(net->first != net->other && net->end - net->start > 2U);
}

/* Findings */

static void add_text(CpText *text, CpRvKind kind, const char *name)
{
    static const char *const words[] = {"Global Label '", "Power symbol '",
                                        "Label '", "Hierarchical Label '"};
    cp_text_add(text, words[rank(kind)]);
    cp_text_add(text, name);
    cp_text_char(text, '\'');
}

static void set_item(const Names *n, CpSnapItem *item, size_t at)
{
    const CpRvDriver driver = driver_at(n, at);
    CpText text;
    cp_text_init(&text, n->w->text, sizeof n->w->text);
    add_text(&text, driver.kind, driver.name);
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

static bool is_item(const Names *n, const CpSnapItem *item, size_t at)
{
    const CpRvDriver driver = driver_at(n, at);
    return (bool)(item->x == driver.x && item->y == driver.y
                  && cp_text_is(cp_snap_text(n->s, item->uuid), driver.uuid));
}

/* True when another finding has this pair. */
static bool has_pair(const Names *n, size_t index, size_t first, size_t other) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < n->s->finding_count; ++i) {
        const CpSnapFinding *finding = &n->s->findings[i];
        const CpSnapItem *items = &n->s->items[finding->items.start];
        if (i != index && is_here(n->s, finding, n->sheet)
            && is_item(n, &items[0], first) && is_item(n, &items[1], other)) {
            return true;
        }
    }
    return false;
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
    set_finding(n, n->s->finding_count - 1U, first, other);
    return true;
}

/* The items stay without a gap, in the order of the findings. */
static void remove_finding(CpSnapshot *s, size_t index)
{
    const CpSnapRange gone = s->findings[index].items;
    for (size_t i = gone.start + gone.count; i < s->item_count; ++i) {
        s->items[i - gone.count] = s->items[i];
    }
    s->item_count -= gone.count;
    for (size_t i = index + 1U; i < s->finding_count; ++i) {
        s->findings[i - 1U] = s->findings[i];
        s->findings[i - 1U].items.start -= gone.count;
    }
    s->finding_count--;
}

/* One finding for each other name. An excluded finding keeps its pair. The
 * result is false when the finding is no longer there, because others have all
 * names. */
static bool settle_net(const Names *n, size_t index, const Net *net)
{
    bool placed = n->s->findings[index].excluded;
    for (size_t at = net->start; at < net->end; ++at) {
        if (!is_first(n, net, at) || at == net->first
            || has_pair(n, index, net->first, at)) {
            continue;
        }
        if (!placed) {
            set_finding(n, index, net->first, at);
            placed = true;
        } else if (!add_finding(n, index, net->first, at)) {
            return true;
        }
    }
    if (!placed) {
        remove_finding(n->s, index);
    }
    return placed;
}

/* KiCad reports each pair that a person excluded, and another pair of the net
 * only in some runs. So the excluded pairs come first, and each other name of
 * the net gets a finding that is not excluded. */
static void settle_lines(const Names *n, CpRvKind line)
{
    CpSnapshot *s = n->s;
    Net net;
    n->w->count = cp_rv_follow(&n->w->map, line);
    cp_index_order(n->w->order, n->w->count, order_driver, NULL);
    for (size_t i = 0U; i < s->finding_count; ++i) {
        if (s->findings[i].excluded && is_here(s, &s->findings[i], n->sheet)
            && read_net(n, &s->findings[i], &net)) {
            set_finding(n, i, net.first, net.other);
        }
    }
    for (size_t i = 0U; i < s->finding_count && !s->overflow;) {
        const bool stays = (bool)(!is_here(s, &s->findings[i], n->sheet)
            || !read_net(n, &s->findings[i], &net)
            || settle_net(n, i, &net));
        i += stays ? 1U : 0U;
    }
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
    settle_lines(&n, CP_RV_WIRE);
    settle_lines(&n, CP_RV_BUS);
}
