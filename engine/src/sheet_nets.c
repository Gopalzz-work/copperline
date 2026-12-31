#include "sheet_read.h"
#include "text.h"

/* Connections from positions. Two wires connect at a common end or at a
 * junction. A crossing without a junction does not connect. A wire end or a pin
 * on the middle of a wire without a junction is not clear, so it is a refusal.
 * Three wire ends without a junction are also not clear.
 * A label connects to each wire and pin at its point. */

typedef struct {
    CpReadProject *project;
    CpReadSheet *file;
    CpSchemError *error;
} Nets;

static unsigned find(unsigned *set, unsigned node)
{
    while (set[node] != node) {
        set[node] = set[set[node]];
        node = set[node];
    }
    return node;
}

static void join(unsigned *set, unsigned a, unsigned b) // NOLINT(bugprone-easily-swappable-parameters)
{
    unsigned left = find(set, a);
    unsigned right = find(set, b);
    if (left < right) {
        set[right] = left;
    } else {
        set[left] = right;
    }
}

static bool between(int64_t value, int64_t a, int64_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)((a <= value && value <= b) || (b <= value && value <= a));
}

static bool on_wire(const CpReadWire *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)((w->x1 == w->x2 && x == w->x1 && between(y, w->y1, w->y2))
                  || (w->y1 == w->y2 && y == w->y1
                      && between(x, w->x1, w->x2)));
}

static bool at_end(const CpReadWire *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)((x == w->x1 && y == w->y1) || (x == w->x2 && y == w->y2));
}

static bool has_junction(const Nets *n, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < n->file->points.count; ++i) {
        const CpReadPoint *p = &n->project->points[n->file->points.start + i];
        if (p->kind == CP_POINT_JUNCTION && p->x == x && p->y == y) {
            return true;
        }
    }
    return false;
}

static bool unclear(const Nets *n, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(has_junction(n, x, y)
        || cp_schem_refuse(n->error, "unclear_contact", n->file->name,
            "A wire end or a pin touches the middle of a wire, or three wires meet, without a junction."));
}

static unsigned wire_node(const Nets *n, size_t wire)
{
    return (unsigned)(n->file->node_start + wire);
}

static unsigned point_node(const Nets *n, size_t point)
{
    return (unsigned)(n->file->node_start + n->file->wires.count + point);
}

/* KiCad connects three wire ends without a junction, but the drawing then looks
 * like a crossing. */
static bool ends_clear(const Nets *n, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t ends = 0U;
    for (size_t i = 0U; i < n->file->wires.count; ++i) {
        ends += at_end(&n->project->wires[n->file->wires.start + i], x, y)
            ? 1U : 0U;
    }
    return (bool)(ends < 3U || unclear(n, x, y));
}

/* Join each wire at this point to the node. A junction joins also at the
 * middle of a wire. */
static bool join_wires(Nets *n, unsigned node, const CpReadPoint *at,
                       bool middle)
{
    for (size_t i = 0U; i < n->file->wires.count; ++i) {
        const CpReadWire *w = &n->project->wires[n->file->wires.start + i];
        if (!on_wire(w, at->x, at->y)) {
            continue;
        }
        if (!middle && !at_end(w, at->x, at->y) && !unclear(n, at->x, at->y)) {
            return false;
        }
        join(n->project->local, node, wire_node(n, i));
    }
    return true;
}

static bool join_wire_ends(Nets *n)
{
    for (size_t i = 0U; i < n->file->wires.count; ++i) {
        const CpReadWire *w = &n->project->wires[n->file->wires.start + i];
        CpReadPoint end;
        cp_zero_bytes(&end, sizeof end);
        end.x = w->x1;
        end.y = w->y1;
        if (!join_wires(n, wire_node(n, i), &end, false)
            || !ends_clear(n, end.x, end.y)) {
            return false;
        }
        end.x = w->x2;
        end.y = w->y2;
        if (!join_wires(n, wire_node(n, i), &end, false)
            || !ends_clear(n, end.x, end.y)) {
            return false;
        }
    }
    return true;
}

/* Join the node to each of the first points at this place. */
static void join_at(Nets *n, unsigned node, const CpReadPoint *at,
                    size_t count)
{
    const CpReadPoint *points = &n->project->points[n->file->points.start];
    for (size_t i = 0U; i < count; ++i) {
        if (points[i].kind != CP_POINT_NO_CONNECT
            && points[i].x == at->x && points[i].y == at->y) {
            join(n->project->local, node, point_node(n, i));
        }
    }
}

/* A label at the point of a label or a sheet pin also connects to it. */
static bool join_points(Nets *n)
{
    const CpReadPoint *points = &n->project->points[n->file->points.start];
    for (size_t i = 0U; i < n->file->points.count; ++i) {
        if (points[i].kind == CP_POINT_NO_CONNECT) {
            continue;
        }
        bool middle = (bool)(points[i].kind != CP_POINT_SHEET_PIN);
        if (!join_wires(n, point_node(n, i), &points[i], middle)) {
            return false;
        }
        join_at(n, point_node(n, i), &points[i], i);
    }
    return true;
}

bool cp_read_pin_used(const CpReadPin *pin, unsigned unit)
{
    return (bool)(pin->style <= 1U && (pin->unit == 0U || pin->unit == unit));
}

static CpReadPoint pin_place(const CpReadSymbol *s, const CpReadPin *pin)
{
    CpReadPoint at;
    cp_zero_bytes(&at, sizeof at);
    at.x = s->x + pin->x;
    at.y = s->y - pin->y;
    return at;
}

static bool join_pin(Nets *n, unsigned node, const CpReadPoint *at)
{
    if (!join_wires(n, node, at, false)) {
        return false;
    }
    join_at(n, node, at, n->file->points.count);
    return true;
}

/* Join the node to each used pin of the symbol at this place. */
static void join_symbol_pins(Nets *n, const CpReadSymbol *s, unsigned node,
                             const CpReadPoint *at)
{
    CpReadProject *p = n->project;
    const CpReadRange pins = p->definitions[s->definition].pins;
    for (size_t k = 0U; k < pins.count; ++k) {
        const CpReadPin *item = &p->pins[pins.start + k];
        const CpReadPoint place = pin_place(s, item);
        if (cp_read_pin_used(item, s->unit) && place.x == at->x
            && place.y == at->y) {
            join(p->local, node, (unsigned)(s->node_start + k));
        }
    }
}

/* Pins at the same point connect without a wire. */
static void join_same_place(Nets *n, size_t symbol, size_t pin) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpReadProject *p = n->project;
    const CpReadSymbol *s = &p->symbols[symbol];
    const CpReadPoint at = pin_place(s, &p->pins[
        p->definitions[s->definition].pins.start + pin]);
    for (size_t i = n->file->symbols.start; i <= symbol; ++i) {
        join_symbol_pins(n, &p->symbols[i], (unsigned)(s->node_start + pin),
                         &at);
    }
}

static bool join_symbol(Nets *n, size_t symbol)
{
    CpReadProject *p = n->project;
    const CpReadSymbol *s = &p->symbols[symbol];
    const CpReadRange pins = p->definitions[s->definition].pins;
    for (size_t i = 0U; i < pins.count; ++i) {
        const CpReadPin *pin = &p->pins[pins.start + i];
        if (!cp_read_pin_used(pin, s->unit)) {
            continue;
        }
        if (pin->hidden && pin->type == CP_PIN_POWER_IN
            && !p->definitions[s->definition].power) {
            return cp_schem_refuse(n->error, "hidden_power_pin", s->id,
                "KiCad connects a hidden power input to a global net.");
        }
        const CpReadPoint at = pin_place(s, pin);
        if (!join_pin(n, (unsigned)(s->node_start + i), &at)) {
            return false;
        }
        join_same_place(n, symbol, i);
    }
    return true;
}

bool cp_read_names_net(const CpReadProject *p, const CpReadSymbol *s)
{
    const CpReadDefinition *d = &p->definitions[s->definition];
    return (bool)(d->power && d->pins.count > 0U
                  && p->pins[d->pins.start].type == CP_PIN_POWER_IN);
}

/* All labels of one sheet with the same name are one net, also a local label
 * and a global label. A power symbol gives its value as a name. */
static void join_name(Nets *n, size_t index)
{
    const CpReadProject *p = n->project;
    const CpReadPoint *points = &p->points[n->file->points.start];
    const char *name = points[index].name;
    for (size_t k = 0U; k < index; ++k) {
        if (points[k].kind <= CP_POINT_GLOBAL
            && cp_text_is(points[k].name, name)) {
            join(n->project->local, point_node(n, index), point_node(n, k));
        }
    }
    for (size_t k = 0U; k < n->file->symbols.count; ++k) {
        const CpReadSymbol *s = &p->symbols[n->file->symbols.start + k];
        if (cp_read_names_net(p, s) && cp_text_is(s->value, name)) {
            join(n->project->local, point_node(n, index),
                 (unsigned)s->node_start);
        }
    }
}

static void join_names(Nets *n)
{
    const CpReadPoint *points = &n->project->points[n->file->points.start];
    for (size_t i = 0U; i < n->file->points.count; ++i) {
        if (points[i].kind <= CP_POINT_GLOBAL) {
            join_name(n, i);
        }
    }
}

static bool number_nodes(CpReadProject *p, CpReadSheet *file,
                         CpSchemError *error)
{
    size_t count = file->wires.count + file->points.count;
    file->node_start = p->local_count;
    for (size_t i = 0U; i < file->symbols.count; ++i) {
        CpReadSymbol *s = &p->symbols[file->symbols.start + i];
        s->node_start = p->local_count + count;
        count += p->definitions[s->definition].pins.count;
    }
    if (count > (size_t)CP_READ_MAX_NODES - p->local_count) {
        return cp_schem_limit(error, file->name);
    }
    for (size_t i = 0U; i < count; ++i) {
        p->local[p->local_count + i] = (unsigned)(p->local_count + i);
    }
    file->node_count = count;
    p->local_count += count;
    return true;
}

static bool connect_file(CpReadProject *p, size_t index, CpSchemError *error)
{
    Nets n = {p, &p->files[index], error};
    if (!number_nodes(p, n.file, error) || !join_wire_ends(&n)
        || !join_points(&n)) {
        return false;
    }
    for (size_t i = 0U; i < n.file->symbols.count; ++i) {
        if (!join_symbol(&n, n.file->symbols.start + i)) {
            return false;
        }
    }
    join_names(&n);
    return true;
}

/* Hierarchy */

static size_t find_file(const CpReadProject *p, const char *name)
{
    size_t i = 0U;
    while (i < p->file_count && !cp_text_is(p->files[i].name, name)) {
        i++;
    }
    return i;
}

static bool add_instance(CpReadProject *p, const CpReadInstance *instance,
                         CpSchemError *error)
{
    const CpReadSheet *file = &p->files[instance->file];
    if (p->instance_count >= (size_t)CP_READ_MAX_FILES
        || file->node_count > (size_t)CP_READ_MAX_NODES - p->set_count) {
        return cp_schem_limit(error, file->name);
    }
    CpReadInstance *out = &p->instances[p->instance_count];
    *out = *instance;
    out->node_start = p->set_count;
    p->instance_count++;
    for (size_t i = 0U; i < file->node_count; ++i) {
        p->set[p->set_count + i] = (unsigned)(p->set_count
            + find(p->local, (unsigned)(file->node_start + i))
            - file->node_start);
    }
    p->set_count += file->node_count;
    return true;
}

static bool add_child(CpReadProject *p, size_t parent, size_t child, // NOLINT(bugprone-easily-swappable-parameters)
                      CpSchemError *error)
{
    const CpReadChild *item = &p->children[child];
    CpReadInstance next;
    cp_zero_bytes(&next, sizeof next);
    next.parent = (int)parent;
    next.child = child;
    next.file = find_file(p, item->file);
    if (!cp_copy(next.path, sizeof next.path, p->instances[parent].path)
        || !cp_append(next.path, sizeof next.path, "/")
        || !cp_append(next.path, sizeof next.path, item->uuid)
        || next.file >= p->file_count) {
        return cp_schem_limit(error, item->file);
    }
    return add_instance(p, &next, error);
}

static bool add_children(CpReadProject *p, size_t parent, CpSchemError *error)
{
    const CpReadRange children = p->files[p->instances[parent].file].children;
    for (size_t k = 0U; k < children.count; ++k) {
        if (!add_child(p, parent, children.start + k, error)) {
            return false;
        }
    }
    return true;
}

/* A sheet that contains itself reaches the limit of the instances. */
static bool add_instances(CpReadProject *p, CpSchemError *error)
{
    CpReadInstance root;
    cp_zero_bytes(&root, sizeof root);
    root.parent = CP_SCHEM_NONE;
    root.path[0] = '/';
    (void)cp_append(root.path, sizeof root.path, p->files[0].uuid);
    if (!add_instance(p, &root, error)) {
        return false;
    }
    for (size_t i = 0U; i < p->instance_count; ++i) {
        if (!add_children(p, i, error)) {
            return false;
        }
    }
    return true;
}

static unsigned instance_node(const CpReadProject *p, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                              size_t node)
{
    const CpReadInstance *item = &p->instances[instance];
    return (unsigned)(item->node_start + node - p->files[item->file].node_start);
}

static size_t point_index(const CpReadSheet *file, size_t point)
{
    return file->node_start + file->wires.count + point - file->points.start;
}

/* Join the node of a sheet pin to each port of the instance with its name. */
static bool join_port(CpReadProject *p, size_t instance, const char *name,
                      unsigned node)
{
    const CpReadSheet *inner = &p->files[p->instances[instance].file];
    bool found = false;
    for (size_t k = 0U; k < inner->points.count; ++k) {
        size_t port = inner->points.start + k;
        if (p->points[port].kind == CP_POINT_PORT
            && cp_text_is(p->points[port].name, name)) {
            found = true;
            join(p->set, node,
                 instance_node(p, instance, point_index(inner, port)));
        }
    }
    return found;
}

/* Join each pin of the child sheet symbol to the port with its name. */
static bool join_ports(CpReadProject *p, size_t instance, CpSchemError *error)
{
    const CpReadInstance *child = &p->instances[instance];
    const CpReadSheet *outer = &p->files[p->instances[child->parent].file];
    for (size_t i = 0U; i < outer->points.count; ++i) {
        size_t at = outer->points.start + i;
        const CpReadPoint *pin = &p->points[at];
        if (pin->kind != CP_POINT_SHEET_PIN || pin->child != child->child) {
            continue;
        }
        if (!join_port(p, instance, pin->name,
                       instance_node(p, (size_t)child->parent,
                                     point_index(outer, at)))) {
            return cp_schem_refuse(error, "sheet_pin_without_port", pin->name,
                "A sheet pin has no hierarchical label with its name.");
        }
    }
    return true;
}

/* All nodes with one global name are one net: the name of a global label or the
 * value of a power symbol. The first node with a name keeps it, and each later
 * one joins it. The table has more slots than a project has names. */
static void join_global(CpReadProject *p, const char *name, unsigned node)
{
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_text(&hash, name);
    size_t at = (size_t)(hash % (uint64_t)CP_READ_NAME_SLOTS);
    for (size_t i = 0U; i < (size_t)CP_READ_NAME_SLOTS
                        && p->names[at].name != NULL; ++i) {
        if (cp_text_is(p->names[at].name, name)) {
            join(p->set, p->names[at].node, node);
            return;
        }
        at = (at + 1U) % (size_t)CP_READ_NAME_SLOTS;
    }
    p->names[at].name = name;
    p->names[at].node = node;
}

static void join_globals_of(CpReadProject *p, size_t instance)
{
    const CpReadSheet *file = &p->files[p->instances[instance].file];
    for (size_t k = 0U; k < file->points.count; ++k) {
        const size_t at = file->points.start + k;
        if (p->points[at].kind == CP_POINT_GLOBAL) {
            join_global(p, p->points[at].name,
                        instance_node(p, instance, point_index(file, at)));
        }
    }
    for (size_t k = 0U; k < file->symbols.count; ++k) {
        const CpReadSymbol *s = &p->symbols[file->symbols.start + k];
        if (cp_read_names_net(p, s)) {
            join_global(p, s->value,
                        instance_node(p, instance, s->node_start));
        }
    }
}

static void join_globals(CpReadProject *p)
{
    cp_zero_bytes(p->names, sizeof p->names);
    for (size_t i = 0U; i < p->instance_count; ++i) {
        join_globals_of(p, i);
    }
}

/* The joined nodes of the same file in the earlier project. */
static bool reuse_nodes(CpReadProject *p, const CpReadProject *previous,
                        size_t index, CpSchemError *error)
{
    CpReadSheet *file = &p->files[index];
    const CpReadSheet *old = &previous->files[file->from];
    if (!number_nodes(p, file, error)) {
        return false;
    }
    for (size_t i = 0U; i < file->node_count; ++i) {
        p->local[file->node_start + i] = (unsigned)(file->node_start
            + previous->local[old->node_start + i] - old->node_start);
    }
    return true;
}

bool cp_read_connect(CpReadProject *project, CpSchemError *error)
{
    return cp_read_connect_again(project, NULL, error);
}

bool cp_read_connect_again(CpReadProject *project,
                           const CpReadProject *previous, CpSchemError *error)
{
    if (project == NULL || error == NULL || project->file_count == 0U) {
        return false;
    }
    for (size_t i = 0U; i < project->file_count; ++i) {
        const bool known = (bool)(previous != NULL
            && project->files[i].from != CP_SCHEM_NONE);
        if (!(known ? reuse_nodes(project, previous, i, error)
                    : connect_file(project, i, error))) {
            return false;
        }
    }
    if (!add_instances(project, error)) {
        return false;
    }
    for (size_t i = 1U; i < project->instance_count; ++i) {
        if (!join_ports(project, i, error)) {
            return false;
        }
    }
    join_globals(project);
    return true;
}

unsigned cp_read_pin_net(CpReadProject *project, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                         size_t symbol, size_t pin)
{
    size_t node = project->symbols[symbol].node_start + pin;
    return find(project->set, instance_node(project, instance, node));
}

unsigned cp_read_point_net(CpReadProject *project, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                           size_t point)
{
    const CpReadSheet *file = &project->files[project->instances[instance].file];
    return find(project->set, instance_node(project, instance,
                                            point_index(file, point)));
}

unsigned cp_read_wire_net(CpReadProject *project, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                          size_t wire)
{
    const CpReadSheet *file = &project->files[project->instances[instance].file];
    return find(project->set, instance_node(project, instance,
        file->node_start + wire - file->wires.start));
}

unsigned cp_read_node_net(const CpReadProject *project, size_t node)
{
    size_t at = node;
    while (project->set[at] != at) {
        at = project->set[at];
    }
    return (unsigned)at;
}
