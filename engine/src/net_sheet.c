#include "net_sheet.h"
#include "index_sort.h"
#include "text.h"

bool cp_net_is_pin(size_t node)
{
    return (bool)(node >= (size_t)CP_RV_FIRST_PIN);
}

const CpRvPin *cp_net_pin(const CpNetSheet *x, size_t node)
{
    return &x->map->pins[node - (size_t)CP_RV_FIRST_PIN];
}

const char *cp_net_pin_name(const CpNetSheet *x, size_t node)
{
    const char *name = cp_rv_word(x->map, cp_net_pin(x, node)->name);
    return name[0] == '\0' ? "~" : name;
}

const CpRvItem *cp_net_item(const CpNetSheet *x, size_t node)
{
    return &x->map->items[cp_net_is_pin(node) ? cp_net_pin(x, node)->item
                                              : node];
}

unsigned cp_net_kind(const CpNetSheet *x, size_t node)
{
    return cp_net_is_pin(node) ? (unsigned)CP_NET_PINS
                               : 1U << (unsigned)x->map->items[node].kind;
}

const char *cp_net_uuid(const CpNetSheet *x, size_t node)
{
    const char *uuid = cp_rv_word(x->map, cp_net_item(x, node)->uuid);
    return x->known == NULL || cp_marks_has_id(x->known, uuid) ? uuid : "";
}

static size_t use_at(const CpNetSheet *x, size_t item)
{
    return x->places->use_of[item];
}

unsigned cp_net_unit(const CpNetSheet *x, size_t item)
{
    const size_t use = use_at(x, item);
    return use < x->map->use_count && x->map->uses[use].unit != 0U
        ? x->map->uses[use].unit : x->map->items[item].unit;
}

/* The map has the pins of each unit that a use of the sheet has. */
bool cp_net_is_used(const CpNetSheet *x, size_t node)
{
    if (!cp_net_is_pin(node)) {
        return true;
    }
    const CpRvPin *pin = cp_net_pin(x, node);
    return (bool)(pin->unit == 0U || pin->unit == cp_net_unit(x, pin->item));
}

const char *cp_net_reference(const CpNetSheet *x, size_t item)
{
    const size_t use = use_at(x, item);
    return cp_rv_word(x->map, use < x->map->use_count
        ? x->map->uses[use].text : x->map->items[item].name);
}

void cp_net_read_uses(const CpNetSheet *x)
{
    const CpRvMap *map = x->map;
    const char *path = cp_snap_text(x->s, x->s->sheets[x->sheet].path);
    for (size_t i = 0U; i < map->item_count; ++i) {
        x->places->use_of[i] = map->use_count;
    }
    for (size_t i = 0U; i < map->use_count; ++i) {
        if (cp_text_is(cp_rv_word(map, map->uses[i].path), path)) {
            x->places->use_of[map->uses[i].item] = i;
        }
    }
}

/* Nodes */

size_t cp_net_limit(const CpNetSheet *x)
{
    return (size_t)CP_RV_FIRST_PIN + x->map->pin_count;
}

size_t cp_net_next(const CpNetSheet *x, size_t node)
{
    return node + 1U == x->map->item_count ? (size_t)CP_RV_FIRST_PIN
                                           : node + 1U;
}

size_t cp_net_first(const CpNetSheet *x)
{
    return x->map->item_count == 0U ? (size_t)CP_RV_FIRST_PIN : 0U;
}

/* The map has the pins in the order of their symbols. */
size_t cp_net_first_pin(const CpNetSheet *x, size_t item)
{
    size_t low = 0U;
    size_t high = x->map->pin_count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const bool before = (bool)(x->map->pins[middle].item < item);
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    return low < x->map->pin_count && x->map->pins[low].item == item
        ? (size_t)CP_RV_FIRST_PIN + low : cp_net_limit(x);
}

/* Places */

int cp_net_by_number(int64_t left, int64_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

static int order_spot(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpNetPlaces *p = context;
    const CpNetSpot *a = &p->spots[left];
    const CpNetSpot *b = &p->spots[right];
    const int order = cp_net_by_number(a->x, b->x);
    return order != 0 ? order : cp_net_by_number(a->y, b->y);
}

static void add_spot(CpNetPlaces *p, size_t node, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpNetSpot spot = {x, y, node};
    p->spots[p->count] = spot;
    p->count++;
}

static CpNetLineList list_of(const CpRvItem *line)
{
    if (line->y == line->y2) {
        return CP_NET_FLAT;
    }
    return line->x == line->x2 ? CP_NET_UPRIGHT : CP_NET_SLANTED;
}

/* The start of a line in its own direction, and the place of the list. */
static int64_t low_end(const CpRvItem *line)
{
    const bool upright = (bool)(list_of(line) == CP_NET_UPRIGHT);
    const int64_t a = upright ? line->y : line->x;
    const int64_t b = upright ? line->y2 : line->x2;
    return a < b ? a : b;
}

static int64_t high_end(const CpRvItem *line)
{
    return list_of(line) == CP_NET_UPRIGHT
        ? line->y + line->y2 - low_end(line)
        : line->x + line->x2 - low_end(line);
}

/* The other lines are in one row. */
static int64_t row_of(const CpRvItem *line)
{
    const CpNetLineList list = list_of(line);
    if (list == CP_NET_SLANTED) {
        return 0;
    }
    return list == CP_NET_FLAT ? line->y : line->x;
}

static int order_line(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRvMap *map = context;
    const CpRvItem *a = &map->items[left];
    const CpRvItem *b = &map->items[right];
    int order = cp_net_by_number(row_of(a), row_of(b));
    order = order != 0 ? order : cp_net_by_number(low_end(a), low_end(b));
    return order != 0 ? order : cp_net_by_number((int64_t)left, (int64_t)right);
}

/* The largest end of the lines from the start of the row to this one. */
static void find_reach(const CpNetSheet *x, size_t list)
{
    CpNetPlaces *p = x->places;
    for (size_t i = 0U; i < p->line_count[list]; ++i) {
        const CpRvItem *line = &x->map->items[p->lines[list][i]];
        const int64_t last = i > 0U ? p->reach[list][i - 1U] : 0;
        const bool same = (bool)(i > 0U
            && row_of(&x->map->items[p->lines[list][i - 1U]]) == row_of(line));
        p->reach[list][i] = same && last > high_end(line) ? last
                                                          : high_end(line);
    }
}

void cp_net_read_places(const CpNetSheet *x)
{
    CpNetPlaces *p = x->places;
    const unsigned lines = (unsigned)(CP_NET_WIRES | CP_NET_BUSES);
    p->count = 0U;
    for (size_t i = 0U; i < (size_t)CP_NET_LINE_LISTS; ++i) {
        p->line_count[i] = 0U;
    }
    for (size_t i = 0U; i < x->map->item_count; ++i) {
        const CpRvItem *item = &x->map->items[i];
        const unsigned kind = cp_net_kind(x, i);
        if ((kind & (unsigned)CP_NET_ANY) != 0U) {
            add_spot(p, i, item->x, item->y);
        }
        if ((kind & (lines | (unsigned)CP_NET_ENTRIES)) != 0U) {
            add_spot(p, i, item->x2, item->y2);
        }
        if ((kind & lines) != 0U) {
            const size_t list = (size_t)list_of(item);
            p->lines[list][p->line_count[list]] = i;
            p->line_count[list]++;
        }
    }
    for (size_t i = 0U; i < x->map->pin_count; ++i) {
        const CpRvPin *pin = &x->map->pins[i];
        add_spot(p, (size_t)CP_RV_FIRST_PIN + i, pin->x, pin->y);
    }
    cp_index_order(p->order, p->count, order_spot, p);
    for (size_t i = 0U; i < (size_t)CP_NET_LINE_LISTS; ++i) {
        cp_index_sort(p->lines[i], p->line_count[i], order_line, x->map);
        find_reach(x, i);
    }
}

/* The first spot of the order that is not before this place. */
static size_t spot_from(const CpNetPlaces *p, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t low = 0U;
    size_t high = p->count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const CpNetSpot *spot = &p->spots[p->order[middle]];
        const bool before = (bool)(spot->x < x
                                   || (spot->x == x && spot->y < y));
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    return low;
}

size_t cp_net_near(const CpNetPlaces *places, const CpSnapItem *item,
                   size_t start)
{
    enum { DISTANCE = 99 };
    const CpNetPlaces *p = places;
    size_t at = start;
    while (at < p->count) {
        const CpNetSpot *spot = &p->spots[p->order[at]];
        if (spot->x > item->x + DISTANCE) {
            return p->count;
        }
        if (spot->x < item->x - DISTANCE) {
            at = spot_from(p, item->x - DISTANCE, item->y - DISTANCE);
        } else if (spot->y < item->y - DISTANCE) {
            at = spot_from(p, spot->x, item->y - DISTANCE);
        } else if (spot->y > item->y + DISTANCE) {
            at = spot_from(p, spot->x + 1, item->y - DISTANCE);
        } else {
            return at;
        }
    }
    return at;
}

/* Lines */

static int64_t row_at(size_t list, const CpNetSpot *spot)
{
    if (list == (size_t)CP_NET_SLANTED) {
        return 0;
    }
    return list == (size_t)CP_NET_FLAT ? spot->y : spot->x;
}

static int64_t place_in(size_t list, const CpNetSpot *spot)
{
    return list == (size_t)CP_NET_UPRIGHT ? spot->y : spot->x;
}

/* The first line of the row that can have the place. */
static size_t start_of(const CpNetSheet *x, size_t list, const CpNetSpot *spot)
{
    const CpNetPlaces *p = x->places;
    const int64_t row = row_at(list, spot);
    size_t low = 0U;
    size_t high = p->line_count[list];
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const int64_t own = row_of(&x->map->items[p->lines[list][middle]]);
        const bool before = (bool)(own < row
            || (own == row && p->reach[list][middle] < place_in(list, spot)));
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    return low;
}

/* True if the place is on the line and not at one of its ends. */
static bool is_through(const CpRvItem *line, const CpNetSpot *spot)
{
    const CpSchemBox box = cp_rv_box_of(line->x, line->y, line->x2, line->y2);
    const bool end = (bool)((line->x == spot->x && line->y == spot->y)
                            || (line->x2 == spot->x && line->y2 == spot->y));
    return (bool)(!end && spot->x >= box.left && spot->x <= box.right
                  && spot->y >= box.top && spot->y <= box.bottom
                  && (line->x2 - line->x) * (spot->y - line->y)
                      == (line->y2 - line->y) * (spot->x - line->x));
}

/* The search ends at a line of another row, or at one that starts after the
 * place. */
static bool is_past(const CpRvItem *line, size_t list, const CpNetSpot *spot)
{
    return (bool)(row_of(line) != row_at(list, spot)
                  || low_end(line) > place_in(list, spot));
}

/* The next line of one list. */
static size_t next_in_list(const CpNetSheet *x, const CpNetSpot *spot,
                           CpNetStep *step)
{
    const CpNetPlaces *p = x->places;
    const size_t count = p->line_count[step->list];
    while (step->at < count) {
        const size_t node = p->lines[step->list][step->at];
        const CpRvItem *line = &x->map->items[node];
        step->at = is_past(line, step->list, spot) ? count : step->at + 1U;
        if (is_through(line, spot)) {
            return node;
        }
    }
    return (size_t)CP_RV_MAX_ITEMS;
}

size_t cp_net_line_through(const CpNetSheet *x, const CpNetSpot *spot,
                           CpNetStep *step)
{
    for (; step->list < (size_t)CP_NET_LINE_LISTS; ++step->list) {
        step->at = step->open ? step->at : start_of(x, step->list, spot);
        step->open = true;
        const size_t node = next_in_list(x, spot, step);
        if (node != (size_t)CP_RV_MAX_ITEMS) {
            return node;
        }
        step->open = false;
    }
    return (size_t)CP_RV_MAX_ITEMS;
}
