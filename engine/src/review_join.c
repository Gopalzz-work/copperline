#include "review.h"
#include "text.h"

/* The names that the drawing of one sheet gives to the net of each pin. KiCad
 * names a net after its highest sheet, so the netlist alone does not say which
 * label a pin has on its own sheet. This follows the wires as KiCad 10 connects
 * them. It is only for names: the netlist of KiCad decides the connections. */

enum {
    MAX_NODES = CP_RV_MAX_ITEMS + CP_RV_MAX_PINS,
    MAX_PLACES = (2 * CP_RV_MAX_ITEMS) + CP_RV_MAX_PINS
};

typedef enum {
    PLACE_END = 0,
    PLACE_SHEET_PIN = 1,
    PLACE_PIN = 2,
    PLACE_LABEL = 3,
    PLACE_DOT = 4,
    PLACE_KINDS = 5
} PlaceKind;

/* A node is an item of the map, or a pin after all items. */
typedef struct {
    PlaceKind kind;
    size_t node;
    int64_t x;
    int64_t y;
} Place;

/* A name on the sheet. Labels, ports, global labels and power symbols with one
 * text are one net. A pin of a child sheet names only its own wires. */
typedef enum {
    SCOPE_SHEET = 0,
    SCOPE_WIRES = 1
} Scope;

typedef struct {
    Scope scope;
    size_t node;
    CpRvWord text;
} Name;

/* Too large for the stack. One process does one review. */
static struct {
    const CpRvMap *map;
    size_t above[MAX_NODES];
    Place places[MAX_PLACES];
    size_t order[MAX_PLACES];
    size_t place_count;
    size_t wires[CP_RV_MAX_ITEMS];
    size_t wire_count;
    size_t buses[CP_RV_MAX_ITEMS];
    size_t bus_count;
    Name names[MAX_NODES];
    size_t name_order[MAX_NODES];
    size_t name_count;
} joins; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static size_t top_of(size_t node)
{
    size_t at = node;
    while (joins.above[at] != at) {
        joins.above[at] = joins.above[joins.above[at]];
        at = joins.above[at];
    }
    return at;
}

static void join(size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t a = top_of(left);
    const size_t b = top_of(right);
    joins.above[a < b ? b : a] = a < b ? a : b;
}

static bool on_line(const CpRvItem *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox box = cp_rv_box_of(w->x, w->y, w->x2, w->y2);
    return (bool)(x >= box.left && x <= box.right && y >= box.top
                  && y <= box.bottom
                  && (w->x2 - w->x) * (y - w->y)
                      == (w->y2 - w->y) * (x - w->x));
}

static bool on_bus(int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool found = false;
    for (size_t i = 0U; i < joins.bus_count && !found; ++i) {
        found = on_line(&joins.map->items[joins.buses[i]], x, y);
    }
    return found;
}

/* Collect */

static void add_place(PlaceKind kind, size_t node, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Place place = {kind, node, x, y};
    joins.places[joins.place_count] = place;
    joins.place_count++;
}

static void add_name(Scope scope, size_t node, CpRvWord text) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Name name = {scope, node, text};
    joins.names[joins.name_count] = name;
    joins.name_count++;
}

static void collect_lines(void)
{
    joins.wire_count = 0U;
    joins.bus_count = 0U;
    for (size_t i = 0U; i < joins.map->item_count; ++i) {
        if (joins.map->items[i].kind == CP_RV_WIRE) {
            joins.wires[joins.wire_count] = i;
            joins.wire_count++;
        } else if (joins.map->items[i].kind == CP_RV_BUS) {
            joins.buses[joins.bus_count] = i;
            joins.bus_count++;
        }
    }
}

/* The end of a bus entry at the bus belongs to the bus. */
static void collect_entry(size_t node)
{
    const CpRvItem *item = &joins.map->items[node];
    if (!on_bus(item->x, item->y)) {
        add_place(PLACE_END, node, item->x, item->y);
    }
    if (!on_bus(item->x2, item->y2)) {
        add_place(PLACE_END, node, item->x2, item->y2);
    }
}

static void collect_item(size_t node)
{
    const CpRvItem *item = &joins.map->items[node];
    if (item->kind == CP_RV_WIRE) {
        add_place(PLACE_END, node, item->x, item->y);
        add_place(PLACE_END, node, item->x2, item->y2);
    } else if (item->kind == CP_RV_BUS_ENTRY) {
        collect_entry(node);
    } else if (item->kind == CP_RV_JUNCTION) {
        add_place(PLACE_DOT, node, item->x, item->y);
    } else if (item->kind == CP_RV_SHEET_PIN) {
        add_place(PLACE_SHEET_PIN, node, item->x, item->y);
        add_name(SCOPE_WIRES, node, item->name);
    } else if (item->kind == CP_RV_LABEL || item->kind == CP_RV_PORT
               || item->kind == CP_RV_GLOBAL) {
        add_place(PLACE_LABEL, node, item->x, item->y);
        add_name(SCOPE_SHEET, node, item->name);
    } else if (item->kind == CP_RV_DIRECTIVE) {
        add_place(PLACE_LABEL, node, item->x, item->y);
    }
}

static int order_places(const void *context, size_t left, size_t right)
{
    (void)context;
    const Place *a = &joins.places[left];
    const Place *b = &joins.places[right];
    if (a->x != b->x) {
        return a->x < b->x ? -1 : 1;
    }
    if (a->y != b->y) {
        return a->y < b->y ? -1 : 1;
    }
    return left < right ? -1 : (int)(left > right);
}

static void collect(const CpRvMap *map)
{
    joins.map = map;
    joins.place_count = 0U;
    joins.name_count = 0U;
    for (size_t i = 0U; i < (size_t)MAX_NODES; ++i) {
        joins.above[i] = i;
    }
    collect_lines();
    for (size_t i = 0U; i < map->item_count; ++i) {
        collect_item(i);
    }
    for (size_t i = 0U; i < map->pin_count; ++i) {
        const CpRvPin *pin = &map->pins[i];
        const size_t node = (size_t)CP_RV_MAX_ITEMS + i;
        add_place(PLACE_PIN, node, pin->x, pin->y);
        if (map->items[pin->item].power) {
            add_name(SCOPE_SHEET, node, map->items[pin->item].value);
        }
    }
    cp_index_order(joins.order, joins.place_count, order_places, NULL);
}

/* Join */

/* A dot, a label, a directive and a pin of a child sheet connect to the middle
 * of a wire. A pin of a symbol at the same place goes to them and not to the
 * wire. A pin of a child sheet does not join a wire end for certain. */
static void join_middle(const Place *place, const bool has[PLACE_KINDS])
{
    const bool label = (bool)(has[PLACE_LABEL]
                              && (has[PLACE_END] || !has[PLACE_PIN]));
    const bool sheet_pin = (bool)(has[PLACE_SHEET_PIN] && !has[PLACE_END]
                                  && !has[PLACE_PIN]);
    if (!has[PLACE_DOT] && !label && !sheet_pin) {
        return;
    }
    for (size_t i = 0U; i < joins.wire_count; ++i) {
        if (on_line(&joins.map->items[joins.wires[i]], place->x, place->y)) {
            join(place->node, joins.wires[i]);
        }
    }
}

/* Join all that is at one place. The result is the number of places. */
static size_t join_place(size_t at)
{
    const Place *first = &joins.places[joins.order[at]];
    bool has[PLACE_KINDS] = {false};
    size_t size = 0U;
    while (at + size < joins.place_count) {
        const Place *place = &joins.places[joins.order[at + size]];
        if (place->x != first->x || place->y != first->y) {
            break;
        }
        has[(size_t)place->kind] = true;
        join(first->node, place->node);
        size++;
    }
    join_middle(first, has);
    return size;
}

static int order_names(const void *context, size_t left, size_t right)
{
    (void)context;
    const Name *a = &joins.names[left];
    const Name *b = &joins.names[right];
    if (a->scope != b->scope) {
        return a->scope < b->scope ? -1 : 1;
    }
    const int order = cp_string_compare(cp_rv_word(joins.map, a->text),
                                        cp_rv_word(joins.map, b->text));
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

static void join_names(void)
{
    cp_index_order(joins.name_order, joins.name_count, order_names, NULL);
    for (size_t i = 1U; i < joins.name_count; ++i) {
        const Name *a = &joins.names[joins.name_order[i - 1U]];
        const Name *b = &joins.names[joins.name_order[i]];
        if (a->scope == b->scope && a->scope != SCOPE_WIRES
            && cp_text_is(cp_rv_word(joins.map, a->text),
                          cp_rv_word(joins.map, b->text))) {
            join(a->node, b->node);
        }
    }
}

/* Results */

/* The nets of all sheets are in one list, so the number has the file. 0 is no
 * net. */
static size_t number_of(size_t file, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (file * (size_t)MAX_NODES) + top_of(node) + 1U;
}

/* The kind of the item of a name. A pin has the name of its power symbol. */
static CpRvKind kind_of(const Name *name)
{
    return name->node < (size_t)CP_RV_MAX_ITEMS
        ? joins.map->items[name->node].kind : CP_RV_SYMBOL;
}

static bool is_global(CpRvKind kind)
{
    return (bool)(kind == CP_RV_GLOBAL || kind == CP_RV_SYMBOL);
}

/* The labels with one text are next to each other, and the list has that name
 * one time for a net. Each pin of a child sheet has its own entry. */
static bool keep_name(CpReview *r, const Name *name, size_t net)
{
    const char *text = cp_rv_word(joins.map, name->text);
    const CpRvKind kind = kind_of(name);
    CpRvNetName *last = r->net_name_count == 0U ? NULL
        : &r->net_names[r->net_name_count - 1U];
    if (last != NULL && kind != CP_RV_SHEET_PIN && last->sheet == 0U
        && last->net == net
        && cp_text_is(cp_review_word(r, last->name), text)) {
        last->port = (bool)(last->port || kind == CP_RV_PORT);
        last->global = (bool)(last->global || is_global(kind));
        return true;
    }
    if (r->net_name_count >= (size_t)CP_RV_MAX_NET_NAMES) {
        return cp_review_limit(r, "names of nets");
    }
    CpRvNetName *out = &r->net_names[r->net_name_count];
    out->net = net;
    out->name = cp_review_keep(r, text);
    out->port = (bool)(kind == CP_RV_PORT);
    out->global = is_global(kind);
    out->sheet = 0U;
    if (kind == CP_RV_SHEET_PIN) {
        const size_t sheet = joins.map->items[name->node].parent;
        out->sheet = cp_review_keep(r, cp_rv_word(joins.map,
            joins.map->items[sheet].uuid));
    }
    r->net_name_count++;
    return true;
}

static bool keep_names(CpReview *r, size_t file)
{
    for (size_t i = 0U; i < joins.name_count; ++i) {
        const Name *name = &joins.names[joins.name_order[i]];
        if (!keep_name(r, name, number_of(file, name->node))) {
            return false;
        }
    }
    return true;
}

bool cp_review_joins(CpReview *review, size_t file)
{
    collect(&review->map);
    for (size_t at = 0U; at < joins.place_count;) {
        at += join_place(at);
    }
    join_names();
    return keep_names(review, file);
}

size_t cp_review_joined(size_t file, size_t pin) // NOLINT(bugprone-easily-swappable-parameters)
{
    return number_of(file, (size_t)CP_RV_MAX_ITEMS + pin);
}

bool cp_review_net_named(const CpReview *review, size_t net, const char *name)
{
    bool found = false;
    for (size_t i = 0U; i < review->net_name_count && !found; ++i) {
        const CpRvNetName *own = &review->net_names[i];
        found = (bool)(own->net == net
            && (name == NULL
                || cp_review_same_name(cp_review_word(review, own->name),
                                       name)));
    }
    return found;
}

static bool in_file(const CpRvNetName *name, size_t file)
{
    const size_t start = file * (size_t)MAX_NODES;
    return (bool)(name->net > start && name->net <= start + (size_t)MAX_NODES);
}

bool cp_review_net_elsewhere(const CpReview *review, size_t file, size_t net, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *name)
{
    bool found = false;
    for (size_t i = 0U; i < review->net_name_count && !found; ++i) {
        const CpRvNetName *own = &review->net_names[i];
        found = (bool)(in_file(own, file) && own->sheet == 0U
            && own->net != net
            && cp_review_same_name(cp_review_word(review, own->name), name));
    }
    return found;
}

/* The net of the pin of this child sheet, or 0. */
static size_t pin_net(const CpReview *review, const CpRvInstance *child,
                      const char *name)
{
    const char *uuid = cp_review_word(review,
                                      review->links[child->link].uuid);
    const size_t file = review->instances[child->parent].file;
    size_t net = 0U;
    for (size_t i = 0U; i < review->net_name_count && net == 0U; ++i) {
        const CpRvNetName *own = &review->net_names[i];
        if (in_file(own, file) && own->sheet != 0U
            && cp_text_is(cp_review_word(review, own->sheet), uuid)
            && cp_text_is(cp_review_word(review, own->name), name)) {
            net = own->net;
        }
    }
    return net;
}

/* The net on the sheet above, through a port, or 0. */
static size_t port_net(const CpReview *review, const CpRvInstance *child,
                       size_t net)
{
    size_t found = 0U;
    for (size_t i = 0U; i < review->net_name_count && found == 0U
                        && child->parent >= 0; ++i) {
        const CpRvNetName *name = &review->net_names[i];
        if (name->net == net && name->port) {
            found = pin_net(review, child, cp_review_word(review, name->name));
        }
    }
    return found;
}

size_t cp_review_net_above(const CpReview *review, int instance, size_t net, // NOLINT(bugprone-easily-swappable-parameters)
                           int target)
{
    int at = instance;
    size_t own = net;
    while (at != target && at >= 0 && own != 0U) {
        const CpRvInstance *here = &review->instances[at];
        own = port_net(review, here, own);
        at = here->parent;
    }
    return at == target ? own : 0U;
}

bool cp_review_net_global(const CpReview *review, size_t net, const char *name)
{
    bool found = false;
    for (size_t i = 0U; i < review->net_name_count && !found; ++i) {
        const CpRvNetName *own = &review->net_names[i];
        found = (bool)(own->net == net && own->global
            && cp_review_same_name(cp_review_word(review, own->name), name));
    }
    return found;
}

/* True when the net that has the stated name on the sheet also has a label with
 * this other name there. */
static bool shares_net(const CpReview *review, size_t file, const char *stated, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *name)
{
    bool found = false;
    for (size_t i = 0U; i < review->net_name_count && !found; ++i) {
        const CpRvNetName *own = &review->net_names[i];
        found = (bool)(in_file(own, file) && own->sheet == 0U
            && cp_review_same_name(cp_review_word(review, own->name), name)
            && cp_review_net_named(review, own->net, stated));
    }
    return found;
}

bool cp_review_net_from(const CpReview *review, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *name, const char *stated)
{
    const CpRvInstance *own = &review->instances[instance];
    const char *place = cp_review_word(review, own->place);
    size_t length = 0U;
    while (place[length] != '\0' && name[length] == place[length]) {
        length++;
    }
    /* A global name has no sheet before it. */
    return (bool)(shares_net(review, own->file, stated, name)
        || (place[length] == '\0'
            && shares_net(review, own->file, stated, &name[length])));
}
