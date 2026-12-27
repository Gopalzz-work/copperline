#include "drawings.h"
#include "text.h"

/* The names that the drawings give to the net of each pin. KiCad names a net
 * after its highest sheet, so the netlist alone does not say which label a pin
 * has on another sheet. The first part follows the wires of one sheet file as
 * KiCad 10 connects them. The second part joins the names of all sheets. It is
 * only for names: the netlist of KiCad decides the connections. */

enum {
    MAX_NODES = CP_RV_MAX_ITEMS + CP_RV_MAX_PINS,
    MAX_PLACES = (2 * CP_RV_MAX_ITEMS) + CP_RV_MAX_PINS,
    MAX_USED_NAMES = 1048576,
    FIRST_GLOBAL = CP_SNAP_MAX_NETS,
    FIRST_USED = FIRST_GLOBAL + CP_RV_MAX_NET_NAMES,
    MAX_GROUP_NODES = FIRST_USED + MAX_USED_NAMES
};

typedef enum {
    PLACE_END = 0,
    PLACE_SHEET_PIN = 1,
    PLACE_PIN = 2,
    PLACE_LABEL = 3,
    PLACE_DOT = 4,
    PLACE_MARK = 5,
    PLACE_KINDS = 6
} PlaceKind;

/* A node is an item of the map, or a pin after all items. */
typedef struct {
    PlaceKind kind;
    size_t node;
    int64_t x;
    int64_t y;
} Place;

/* A name on the sheet. Labels, ports, global labels and power symbols with one
 * text are usually one net. A pin of a child sheet names only its own wires. */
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
    /* The net of each node in the list of names, or 0. */
    size_t nets[MAX_NODES];
} joins; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* A node is a net of the netlist, a global name, or a name of a file in one use
 * of that file. owner of the top node is one more than the net of the group, or
 * 0. */
static struct {
    uint32_t above[MAX_GROUP_NODES];
    uint32_t owner[MAX_GROUP_NODES];
    size_t used[CP_MAX_SHEETS];
    /* All names in order, and then one entry for each global name. */
    size_t order[CP_RV_MAX_NET_NAMES];
    size_t global_count;
} groups; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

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
    } else if (item->kind == CP_RV_NO_CONNECT) {
        add_place(PLACE_MARK, node, item->x, item->y);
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

static void start(const CpRvMap *map)
{
    joins.map = map;
    joins.place_count = 0U;
    joins.name_count = 0U;
    for (size_t i = 0U; i < (size_t)MAX_NODES; ++i) {
        joins.above[i] = i;
        joins.nets[i] = 0U;
    }
    collect_lines();
}

static void collect(const CpRvMap *map)
{
    start(map);
    for (size_t i = 0U; i < map->item_count; ++i) {
        collect_item(i);
    }
    for (size_t i = 0U; i < map->pin_count; ++i) {
        const CpRvPin *pin = &map->pins[i];
        const size_t node = (size_t)CP_RV_MAX_ITEMS + i;
        add_place(PLACE_PIN, node, pin->x, pin->y);
        if (pin->names_net) {
            add_name(SCOPE_SHEET, node, pin->net_name);
        }
    }
    cp_index_order(joins.order, joins.place_count, order_places, NULL);
}

/* The buses and what names them, or the wires too. A bus follows the rules of a
 * wire, so it is in the list of the wires here. */
static void collect_buses(const CpRvMap *map, bool wires)
{
    start(map);
    joins.wire_count = wires ? joins.wire_count : 0U;
    for (size_t i = 0U; i < joins.bus_count; ++i) {
        joins.wires[joins.wire_count] = joins.buses[i];
        joins.wire_count++;
    }
    for (size_t i = 0U; i < joins.wire_count; ++i) {
        const CpRvItem *line = &map->items[joins.wires[i]];
        add_place(PLACE_END, joins.wires[i], line->x, line->y);
        add_place(PLACE_END, joins.wires[i], line->x2, line->y2);
    }
    for (size_t i = 0U; i < map->item_count; ++i) {
        const CpRvKind kind = map->items[i].kind;
        if (kind != CP_RV_WIRE && kind != CP_RV_BUS_ENTRY) {
            collect_item(i);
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
    const size_t c = top_of(a->node);
    const size_t d = top_of(b->node);
    if (order != 0 || c != d) {
        return order != 0 ? order : (c < d ? -1 : 1);
    }
    return left < right ? -1 : (int)(left > right);
}

static void join_places(void)
{
    for (size_t at = 0U; at < joins.place_count;) {
        at += join_place(at);
    }
    cp_index_order(joins.name_order, joins.name_count, order_names, NULL);
}

/* Keep the names */

/* The kind of the item of a name. A pin with a name has the kind of a symbol. */
static CpRvKind kind_of(const Name *name)
{
    return name->node < (size_t)CP_RV_MAX_ITEMS
        ? joins.map->items[name->node].kind : CP_RV_SYMBOL;
}

/* A power symbol can also name a net of its own sheet only. */
static bool is_global(const Name *name)
{
    const CpRvKind kind = kind_of(name);
    if (kind != CP_RV_SYMBOL) {
        return (bool)(kind == CP_RV_GLOBAL);
    }
    const CpRvPin *pin =
        &joins.map->pins[name->node - (size_t)CP_RV_MAX_ITEMS];
    return (bool)!joins.map->items[pin->item].power_local;
}

/* The labels with one text on one net are next to each other, so the list has
 * that name one time for the net. Each pin of a child sheet has its own
 * entry. */
static bool keep_name(CpDrawings *r, size_t start, const Name *name)
{
    const char *text = cp_rv_word(joins.map, name->text);
    const CpRvKind kind = kind_of(name);
    size_t *net = &joins.nets[top_of(name->node)];
    CpRvNetName *last = r->net_name_count == start ? NULL
        : &r->net_names[r->net_name_count - 1U];
    if (last != NULL && kind != CP_RV_SHEET_PIN && last->net == *net
        && cp_text_is(cp_drawings_word(r, last->name), text)) {
        last->port = (bool)(last->port || kind == CP_RV_PORT);
        last->global = (bool)(last->global || is_global(name));
        return true;
    }
    if (r->net_name_count >= (size_t)CP_RV_MAX_NET_NAMES) {
        return cp_drawings_limit(r, "names of nets");
    }
    CpRvNetName *out = &r->net_names[r->net_name_count];
    r->net_name_count++;
    *net = *net == 0U ? r->net_name_count : *net;
    out->net = *net;
    out->name = cp_drawings_keep(r, text);
    out->port = (bool)(kind == CP_RV_PORT);
    out->global = is_global(name);
    out->sheet = 0U;
    if (kind == CP_RV_SHEET_PIN) {
        const size_t sheet = joins.map->items[name->node].parent;
        out->sheet = cp_drawings_keep(r, cp_rv_word(joins.map,
            joins.map->items[sheet].uuid));
    }
    return true;
}

bool cp_drawings_joins(CpDrawings *drawings, size_t file)
{
    CpRvFile *own = &drawings->files[file];
    collect(&drawings->map);
    join_places();
    own->name_start = drawings->net_name_count;
    for (size_t i = 0U; i < joins.name_count; ++i) {
        if (!keep_name(drawings, own->name_start,
                       &joins.names[joins.name_order[i]])) {
            return false;
        }
    }
    own->name_count = drawings->net_name_count - own->name_start;
    return true;
}

size_t cp_drawings_joined(size_t pin)
{
    return joins.nets[top_of((size_t)CP_RV_MAX_ITEMS + pin)];
}

/* The names of a pin of a child sheet are last in the order. KiCad joins the
 * other names of one sheet with one text. */
size_t cp_rv_follow(const CpRvMap *map, CpRvLines lines)
{
    size_t count = 0U;
    if (lines != CP_RV_WIRES) {
        collect_buses(map, lines == CP_RV_ALL_LINES);
    } else {
        collect(map);
    }
    join_places();
    while (count < joins.name_count
           && joins.names[joins.name_order[count]].scope == SCOPE_SHEET) {
        const Name *name = &joins.names[joins.name_order[count]];
        const Name *last = count == 0U
            ? name : &joins.names[joins.name_order[count - 1U]];
        if (cp_text_is(cp_rv_word(map, last->text), cp_rv_word(map, name->text))) {
            join(last->node, name->node);
        }
        count++;
    }
    return count;
}

size_t cp_rv_group(size_t node)
{
    return top_of(node);
}

CpRvDriver cp_rv_driver(size_t index)
{
    const Name *name = &joins.names[joins.name_order[index]];
    const bool pin = (bool)(name->node >= (size_t)CP_RV_MAX_ITEMS);
    const CpRvPin *own = pin
        ? &joins.map->pins[name->node - (size_t)CP_RV_MAX_ITEMS] : NULL;
    const CpRvItem *item = pin ? NULL : &joins.map->items[name->node];
    const CpRvDriver driver = {kind_of(name),
        cp_rv_word(joins.map, pin ? 0U : item->uuid),
        cp_rv_word(joins.map, name->text), pin ? own->x : item->x,
        pin ? own->y : item->y, top_of(name->node),
        (bool)(pin && !joins.map->items[own->item].power)};
    return driver;
}

/* Groups */

static size_t group_of(size_t node)
{
    size_t at = node;
    while (groups.above[at] != at) {
        groups.above[at] = groups.above[groups.above[at]];
        at = groups.above[at];
    }
    return at;
}

/* KiCad does not always join the wires that have one name. The netlist decides,
 * so a group never has two of its nets. */
static void join_group(size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t a = group_of(left);
    const size_t b = group_of(right);
    if (a != b && (groups.owner[a] == 0U || groups.owner[b] == 0U)) {
        const size_t top = a < b ? a : b;
        groups.owner[top] = groups.owner[a] == 0U ? groups.owner[b]
                                                  : groups.owner[a];
        groups.above[a < b ? b : a] = (uint32_t)top;
    }
}

/* The node of a net of the list in one use of its file. */
static size_t node_of(const CpDrawings *r, size_t instance, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    return groups.used[instance] + (net - 1U)
        - r->files[r->instances[instance].file].name_start;
}

static bool number_uses(CpDrawings *r)
{
    size_t next = (size_t)FIRST_USED;
    groups.global_count = 0U;
    for (size_t i = 0U; i < r->instance_count; ++i) {
        const size_t count = r->files[r->instances[i].file].name_count;
        if (count > (size_t)MAX_GROUP_NODES - next) {
            return cp_drawings_limit(r, "names of nets in all sheets");
        }
        groups.used[i] = next;
        next += count;
    }
    for (size_t i = 0U; i < next; ++i) {
        groups.above[i] = (uint32_t)i;
        groups.owner[i] = i < (size_t)FIRST_GLOBAL ? (uint32_t)i + 1U : 0U;
    }
    return true;
}

/* The labels, the ports and the power symbols with one text are next to each
 * other in the list of the file. */
static void join_texts(const CpDrawings *r, size_t instance)
{
    const CpRvFile *file = &r->files[r->instances[instance].file];
    for (size_t i = 1U; i < file->name_count; ++i) {
        const CpRvNetName *a = &r->net_names[file->name_start + i - 1U];
        const CpRvNetName *b = &r->net_names[file->name_start + i];
        if (b->sheet == 0U && cp_text_is(cp_drawings_word(r, a->name),
                                         cp_drawings_word(r, b->name))) {
            join_group(node_of(r, instance, a->net),
                       node_of(r, instance, b->net));
        }
    }
}

/* A pin of a child sheet goes to each port with its name on that sheet. */
static void join_sheet_pin(const CpDrawings *r, size_t child, // NOLINT(bugprone-easily-swappable-parameters)
                           const CpRvNetName *pin)
{
    const CpRvInstance *own = &r->instances[child];
    const CpRvFile *file = &r->files[own->file];
    const char *name = cp_drawings_word(r, pin->name);
    for (size_t i = 0U; i < file->name_count; ++i) {
        const CpRvNetName *port = &r->net_names[file->name_start + i];
        if (port->port && cp_text_is(cp_drawings_word(r, port->name), name)) {
            join_group(node_of(r, (size_t)own->parent, pin->net),
                 node_of(r, child, port->net));
        }
    }
}

static void join_ports(const CpDrawings *r, size_t child)
{
    const CpRvInstance *own = &r->instances[child];
    if (own->parent < 0) {
        return;
    }
    const CpRvFile *file = &r->files[r->instances[own->parent].file];
    const char *uuid = cp_drawings_word(r, r->links[own->link].uuid);
    for (size_t i = 0U; i < file->name_count; ++i) {
        const CpRvNetName *pin = &r->net_names[file->name_start + i];
        if (pin->sheet != 0U
            && cp_text_is(cp_drawings_word(r, pin->sheet), uuid)) {
            join_sheet_pin(r, child, pin);
        }
    }
}

static int order_kept(const void *context, size_t left, size_t right)
{
    const CpDrawings *r = context;
    const int order = cp_string_compare(
        cp_drawings_word(r, r->net_names[left].name),
        cp_drawings_word(r, r->net_names[right].name));
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

/* A global name is one node, and many sheets can have it. */
static void join_globals(const CpDrawings *r)
{
    cp_index_order(groups.order, r->net_name_count, order_kept, r);
    groups.global_count = 0U;
    for (size_t i = 0U; i < r->net_name_count; ++i) {
        const size_t at = groups.order[i];
        if (!r->net_names[at].global) {
            continue;
        }
        const size_t last = groups.global_count == 0U ? at
            : groups.order[groups.global_count - 1U];
        if (last != at
            && cp_text_is(cp_drawings_word(r, r->net_names[last].name),
                          cp_drawings_word(r, r->net_names[at].name))) {
            join_group((size_t)FIRST_GLOBAL + last,
                       (size_t)FIRST_GLOBAL + at);
        } else {
            groups.order[groups.global_count] = at;
            groups.global_count++;
        }
    }
}

static void join_used_globals(const CpDrawings *r, size_t instance)
{
    const CpRvFile *file = &r->files[r->instances[instance].file];
    for (size_t i = 0U; i < file->name_count; ++i) {
        const size_t at = file->name_start + i;
        if (r->net_names[at].global) {
            join_group((size_t)FIRST_GLOBAL + at,
                 node_of(r, instance, r->net_names[at].net));
        }
    }
}

/* The name after the path of the sheet, or NULL. */
static const char *name_below(const CpDrawings *r, size_t instance,
                              const char *name)
{
    const char *place = cp_drawings_word(r, r->instances[instance].place);
    size_t length = 0U;
    while (place[length] != '\0' && name[length] == place[length]) {
        length++;
    }
    return place[length] == '\0' ? &name[length] : NULL;
}

/* The netlist names a net after a label: /A/OUT is the label OUT of the sheet
 * /A/, and OUT is a global name. This also finds the nets of a bus. */
static void join_label(const CpDrawings *r, size_t net, size_t instance) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const char *name = name_below(r, instance,
                                  cp_snap_text(s, s->nets[net].name));
    const CpRvFile *file = &r->files[r->instances[instance].file];
    for (size_t i = 0U; i < file->name_count && name != NULL; ++i) {
        const CpRvNetName *own = &r->net_names[file->name_start + i];
        if (own->sheet == 0U && !own->global
            && cp_drawings_same_name(cp_drawings_word(r, own->name), name)) {
            join_group(net, node_of(r, instance, own->net));
        }
    }
}

static void join_global_label(const CpDrawings *r, size_t net)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const char *name = cp_snap_text(s, s->nets[net].name);
    for (size_t i = 0U; i < groups.global_count; ++i) {
        const size_t at = groups.order[i];
        if (cp_drawings_same_name(cp_drawings_word(r, r->net_names[at].name),
                                  name)) {
            join_group(net, (size_t)FIRST_GLOBAL + at);
        }
    }
}

static void join_pins(const CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    for (size_t i = 0U; i < s->pin_count; ++i) {
        const CpRvSpot *spot = &r->spots[i];
        if (spot->placed && spot->net != 0U) {
            join_group(s->pins[i].net,
                       node_of(r, (size_t)spot->instance, spot->net));
        }
    }
}

/* The first joins win, so the netlist comes first: the pins, and then the names
 * that it has. After that, the names of one sheet, the ports and the global
 * names join what the netlist does not say. */
bool cp_drawings_groups(CpDrawings *drawings)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    if (!number_uses(drawings)) {
        return false;
    }
    join_globals(drawings);
    join_pins(drawings);
    for (size_t i = 0U; i < s->net_count; ++i) {
        join_global_label(drawings, i);
        for (size_t k = 0U; k < drawings->instance_count; ++k) {
            join_label(drawings, i, k);
        }
    }
    for (size_t i = 0U; i < drawings->instance_count; ++i) {
        join_texts(drawings, i);
    }
    for (size_t i = 0U; i < drawings->instance_count; ++i) {
        join_ports(drawings, i);
    }
    for (size_t i = 0U; i < drawings->instance_count; ++i) {
        join_used_globals(drawings, i);
    }
    return true;
}

CpRvNameUse cp_drawings_name_use(const CpDrawings *drawings, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                                 size_t net, const char *name)
{
    const CpRvFile *file = &drawings->files[drawings->instances[instance].file];
    const size_t group = group_of(net);
    CpRvNameUse use = CP_NAME_NOT_THERE;
    for (size_t i = 0U; i < file->name_count && use != CP_NAME_OF_NET; ++i) {
        const CpRvNetName *own = &drawings->net_names[file->name_start + i];
        if (!cp_drawings_same_name(cp_drawings_word(drawings, own->name), name)) {
            continue;
        }
        const bool same = (bool)(group_of(
            node_of(drawings, instance, own->net)) == group);
        if (own->sheet == 0U) {
            use = same ? CP_NAME_OF_NET : CP_NAME_OF_OTHER;
        } else if (same && use == CP_NAME_NOT_THERE) {
            use = CP_NAME_OF_SHEET_PIN;
        }
    }
    return use;
}
