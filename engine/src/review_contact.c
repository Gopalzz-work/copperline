#include "review.h"
#include "text.h"

/* Where wires, pins and labels touch. The rules follow KiCad 10: a wire
 * connects at its ends and at a dot. A pin or a wire end on the middle of a
 * wire without a dot looks connected, but KiCad does not connect it. */

typedef enum {
    POINT_WIRE_END = 0,
    POINT_PIN = 1,
    POINT_SHEET_PIN = 2,
    POINT_LABEL = 3,
    POINT_MARK = 4,
    POINT_ENTRY = 5
} PointKind;

enum {
    MAX_POINTS = (2 * CP_RV_MAX_ITEMS) + CP_RV_MAX_PINS,
    /* A person cannot see a gap up to this length on paper. */
    NEAR = 1270000,
    T_BRANCHES = 3
};

/* A place where an object can connect. item is an item of the map. */
typedef struct {
    PointKind kind;
    size_t item;
    size_t pin;
    int64_t x;
    int64_t y;
} Point;

typedef struct {
    CpReview *review;
    size_t file;
    size_t count;
    size_t wire_count;
    size_t dot_count;
} Contacts;

/* Too large for the stack. One process does one review, and no function here
 * calls itself. */
static struct {
    Point points[MAX_POINTS];
    size_t order[MAX_POINTS];
    size_t wires[CP_RV_MAX_ITEMS];
    size_t dots[CP_RV_MAX_ITEMS];
} work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char *kind_word(CpRvKind kind)
{
    static const char *const words[] = {"symbol", "sheet", "sheet pin", "wire",
        "bus", "bus entry", "dot", "no-connect mark", "label", "global label",
        "port", "directive", "text", "picture", "graphic"};
    return words[(size_t)kind];
}

CpRvName cp_review_object(CpReview *review, const CpRvItem *item)
{
    const char *name = cp_rv_word(&review->map, item->name);
    char text[CP_NAME_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    if (item->kind != CP_RV_SYMBOL) {
        cp_text_add(&out, kind_word(item->kind));
        cp_text_add(&out, name[0] == '\0' ? "" : " ");
    }
    /* A long text keeps its start, up to a whole character. */
    for (size_t i = 0U; name[i] != '\0' && name[i] != '\n'; ++i) {
        if (i >= 60U && ((unsigned char)name[i] & 0xC0U) != 0x80U) {
            cp_text_add(&out, "...");
            break;
        }
        cp_text_char(&out, name[i]);
    }
    if (item->kind == CP_RV_SYMBOL && name[0] == '\0') {
        cp_text_add(&out, "symbol without a reference");
    }
    return cp_review_keep(review, text);
}

/* Points */

static void add_point(Contacts *c, PointKind kind, size_t item, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t pin, int64_t x, int64_t y)
{
    if (c->count < (size_t)MAX_POINTS) {
        const Point point = {kind, item, pin, x, y};
        work.points[c->count] = point;
        c->count++;
    }
}

static void add_item_points(Contacts *c, size_t index)
{
    const CpRvItem *item = &c->review->map.items[index];
    switch (item->kind) {
    case CP_RV_WIRE:
        work.wires[c->wire_count] = index;
        c->wire_count++;
        add_point(c, POINT_WIRE_END, index, 0U, item->x, item->y);
        add_point(c, POINT_WIRE_END, index, 0U, item->x2, item->y2);
        break;
    case CP_RV_BUS_ENTRY:
        add_point(c, POINT_ENTRY, index, 0U, item->x, item->y);
        add_point(c, POINT_ENTRY, index, 0U, item->x2, item->y2);
        break;
    case CP_RV_JUNCTION:
        work.dots[c->dot_count] = index;
        c->dot_count++;
        break;
    case CP_RV_SHEET_PIN:
        add_point(c, POINT_SHEET_PIN, index, 0U, item->x, item->y);
        break;
    case CP_RV_LABEL:
    case CP_RV_GLOBAL:
    case CP_RV_PORT:
        add_point(c, POINT_LABEL, index, 0U, item->x, item->y);
        break;
    case CP_RV_NO_CONNECT:
        add_point(c, POINT_MARK, index, 0U, item->x, item->y);
        break;
    case CP_RV_SYMBOL:
    case CP_RV_SHEET:
    case CP_RV_BUS:
    case CP_RV_DIRECTIVE:
    case CP_RV_TEXT:
    case CP_RV_IMAGE:
    case CP_RV_GRAPHIC:
    default:
        break;
    }
}

static int order_points(const void *context, size_t left, size_t right)
{
    (void)context;
    const Point *a = &work.points[left];
    const Point *b = &work.points[right];
    if (a->x != b->x) {
        return a->x < b->x ? -1 : 1;
    }
    if (a->y != b->y) {
        return a->y < b->y ? -1 : 1;
    }
    return left < right ? -1 : (int)(left > right);
}

static void collect(Contacts *c)
{
    const CpRvMap *map = &c->review->map;
    for (size_t i = 0U; i < map->item_count; ++i) {
        add_item_points(c, i);
    }
    /* A hidden pin connects by its name and not by its place. */
    for (size_t i = 0U; i < map->pin_count; ++i) {
        if (!map->pins[i].hidden) {
            add_point(c, POINT_PIN, map->pins[i].item, i, map->pins[i].x,
                      map->pins[i].y);
        }
    }
    cp_index_order(work.order, c->count, order_points, NULL);
}

/* Reports */

static CpRvName point_name(CpReview *r, const Point *point)
{
    const CpRvItem *item = &r->map.items[point->item];
    const CpRvName object = cp_review_object(r, item);
    if (point->kind != POINT_PIN) {
        return object;
    }
    const CpRvName pin = cp_review_keep_two(r, " pin ",
        cp_rv_word(&r->map, r->map.pins[point->pin].number));
    return cp_review_keep_two(r, cp_review_word(r, object),
                              cp_review_word(r, pin));
}

static void report(const Contacts *c, CpRvRule rule, const CpRvItem *item, // NOLINT(bugprone-easily-swappable-parameters)
                   CpRvName object, CpRvName other, int64_t x, int64_t y)
{
    const CpRvFinding finding = {rule, c->file, CP_RV_NONE,
        cp_review_keep(c->review, cp_rv_word(&c->review->map, item->uuid)),
        object, other, x, y, true};
    cp_review_find(c->review, &finding);
}

static void report_point(const Contacts *c, CpRvRule rule, const Point *point,
                         CpRvName other)
{
    report(c, rule, &c->review->map.items[point->item],
           point_name(c->review, point), other, point->x, point->y);
}

/* Geometry */

/* The square of a long distance does not fit in 64 bits. */
static bool is_near(int64_t dx, int64_t dy) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(dx >= -NEAR && dx <= NEAR && dy >= -NEAR && dy <= NEAR
                  && (dx * dx) + (dy * dy) <= (int64_t)NEAR * NEAR);
}

/* The cross product of the wire and the place. Zero is on the line. */
static bool on_wire(const CpRvItem *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox box = cp_rv_box_of(w->x, w->y, w->x2, w->y2);
    return (bool)(x >= box.left && x <= box.right && y >= box.top
                  && y <= box.bottom
                  && (w->x2 - w->x) * (y - w->y)
                      == (w->y2 - w->y) * (x - w->x));
}

static bool at_end(const CpRvItem *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)((w->x == x && w->y == y) || (w->x2 == x && w->y2 == y));
}

static bool in_middle(const CpRvItem *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(on_wire(w, x, y) && !at_end(w, x, y));
}

/* The distance to a wire that is horizontal or vertical. A slanted wire uses
 * its ends, because it is a finding itself. */
static bool wire_near(const CpRvItem *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox box = cp_rv_box_of(w->x, w->y, w->x2, w->y2);
    int64_t dx = x < box.left ? box.left - x : 0;
    int64_t dy = y < box.top ? box.top - y : 0;
    dx = x > box.right ? x - box.right : dx;
    dy = y > box.bottom ? y - box.bottom : dy;
    if (w->x != w->x2 && w->y != w->y2) {
        return false;
    }
    return is_near(dx, dy);
}

static bool has_dot(const Contacts *c, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < c->dot_count; ++i) {
        const CpRvItem *dot = &c->review->map.items[work.dots[i]];
        if (dot->x == x && dot->y == y) {
            return true;
        }
    }
    return false;
}

/* Rules */

/* The number of points at one place, from the sorted list. */
static size_t group_size(const Contacts *c, size_t at)
{
    size_t size = 1U;
    const Point *first = &work.points[work.order[at]];
    while (at + size < c->count
           && work.points[work.order[at + size]].x == first->x
           && work.points[work.order[at + size]].y == first->y) {
        size++;
    }
    return size;
}

/* The lines that a person sees at a dot. */
static size_t count_branches(const Contacts *c, const CpRvItem *dot)
{
    const CpRvMap *map = &c->review->map;
    size_t branches = 0U;
    for (size_t i = 0U; i < map->item_count; ++i) {
        const CpRvItem *w = &map->items[i];
        if (w->kind != CP_RV_WIRE && w->kind != CP_RV_BUS) {
            continue;
        }
        if (at_end(w, dot->x, dot->y)) {
            branches++;
        } else if (on_wire(w, dot->x, dot->y)) {
            branches += 2U;
        }
    }
    for (size_t i = 0U; i < c->count; ++i) {
        const Point *p = &work.points[i];
        branches += (p->kind == POINT_PIN || p->kind == POINT_SHEET_PIN
                     || p->kind == POINT_ENTRY)
            && p->x == dot->x && p->y == dot->y ? 1U : 0U;
    }
    return branches;
}

static void check_dots(const Contacts *c)
{
    for (size_t i = 0U; i < c->dot_count; ++i) {
        const CpRvItem *dot = &c->review->map.items[work.dots[i]];
        const size_t branches = count_branches(c, dot);
        if (branches < (size_t)T_BRANCHES) {
            report(c, CP_RULE_FALSE_JUNCTION, dot,
                   cp_review_object(c->review, dot), 0U, dot->x, dot->y);
        } else if (branches > (size_t)T_BRANCHES) {
            report(c, CP_RULE_FOUR_WAY, dot, cp_review_object(c->review, dot),
                   0U, dot->x, dot->y);
        }
    }
}

/* The first wire that the place is in the middle of, or NULL. */
static const CpRvItem *wire_through(const Contacts *c, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < c->wire_count; ++i) {
        const CpRvItem *w = &c->review->map.items[work.wires[i]];
        if (in_middle(w, x, y)) {
            return w;
        }
    }
    return NULL;
}

/* A label connects to the middle of a wire. The other points need a dot. */
static bool check_middle(const Contacts *c, size_t at, size_t size) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Point *first = &work.points[work.order[at]];
    const CpRvItem *w = wire_through(c, first->x, first->y);
    if (w == NULL) {
        return false;
    }
    if (has_dot(c, first->x, first->y)) {
        return true;
    }
    for (size_t i = 0U; i < size; ++i) {
        const Point *p = &work.points[work.order[at + i]];
        if (p->kind == POINT_WIRE_END || p->kind == POINT_PIN
            || p->kind == POINT_SHEET_PIN) {
            report_point(c, CP_RULE_NOT_CONNECTED, p,
                         cp_review_object(c->review, w));
            break;
        }
    }
    return true;
}

/* KiCad connects three ends without a dot, but a reader can doubt it. */
static void check_ends(const Contacts *c, size_t at, size_t size) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t branches = 0U;
    const Point *first = &work.points[work.order[at]];
    for (size_t i = 0U; i < size; ++i) {
        const PointKind kind = work.points[work.order[at + i]].kind;
        branches += kind != POINT_LABEL && kind != POINT_MARK ? 1U : 0U;
    }
    if (branches >= (size_t)T_BRANCHES && !has_dot(c, first->x, first->y)) {
        report_point(c, CP_RULE_NO_DOT, first, 0U);
    }
}

/* The nearest object that a loose end almost touches. */
static CpRvName near_object(const Contacts *c, const Point *p)
{
    for (size_t i = 0U; i < c->count; ++i) {
        const Point *other = &work.points[i];
        if (other->kind != POINT_LABEL && other->kind != POINT_MARK
            && (other->item != p->item || other->kind != p->kind)
            && is_near(other->x - p->x, other->y - p->y)) {
            return point_name(c->review, other);
        }
    }
    for (size_t i = 0U; i < c->wire_count; ++i) {
        const CpRvItem *w = &c->review->map.items[work.wires[i]];
        if (work.wires[i] != p->item && wire_near(w, p->x, p->y)) {
            return cp_review_object(c->review, w);
        }
    }
    return 0U;
}

/* Only an end that touches nothing can be a near miss. A pin is part of the
 * search, but it is not a loose end: a wire that passes it at one grid step is
 * usual. A pin that is not on the grid is a finding of its own. */
static void check_loose(const Contacts *c, const Point *p)
{
    if (p->kind == POINT_PIN || p->kind == POINT_SHEET_PIN
        || p->kind == POINT_ENTRY) {
        return;
    }
    const CpRvName other = near_object(c, p);
    if (other != 0U) {
        report_point(c, CP_RULE_NEAR_MISS, p, other);
    }
}

static bool off_grid(int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(x % CP_RV_GRID != 0 || y % CP_RV_GRID != 0);
}

/* One finding for each object, at its first place that is not on the grid. */
static void check_grid(const Contacts *c)
{
    size_t last = (size_t)CP_RV_MAX_ITEMS;
    for (size_t i = 0U; i < c->count; ++i) {
        const Point *p = &work.points[i];
        if (off_grid(p->x, p->y) && p->item != last) {
            report_point(c, CP_RULE_OFF_GRID, p, 0U);
            last = p->item;
        }
    }
}

static void check_slant(const Contacts *c)
{
    const CpRvMap *map = &c->review->map;
    for (size_t i = 0U; i < map->item_count; ++i) {
        const CpRvItem *w = &map->items[i];
        if ((w->kind == CP_RV_WIRE || w->kind == CP_RV_BUS)
            && w->x != w->x2 && w->y != w->y2) {
            report(c, CP_RULE_SLANTED, w, cp_review_object(c->review, w), 0U,
                   (w->x + w->x2) / 2, (w->y + w->y2) / 2);
        }
    }
}

static void check_place(const Contacts *c, size_t at, size_t size) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (check_middle(c, at, size)) {
        return;
    }
    check_ends(c, at, size);
    if (size == 1U) {
        check_loose(c, &work.points[work.order[at]]);
    }
}

void cp_review_contacts(CpReview *review, size_t file)
{
    Contacts c = {review, file, 0U, 0U, 0U};
    collect(&c);
    check_dots(&c);
    for (size_t at = 0U; at < c.count; at += group_size(&c, at)) {
        check_place(&c, at, group_size(&c, at));
    }
    check_grid(&c);
    check_slant(&c);
}
