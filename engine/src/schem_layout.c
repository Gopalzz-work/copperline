#include "schem_layout.h"
#include "text.h"

/* Simple placement: one cell for each symbol unit, child sheet, power flag and
 * port. The cells are in rows and do not overlap. Each pin has a short wire to
 * a label. Two or more adjacent pins of one side with the same net share one
 * bar and one label. */

enum {
    GRID = 1270000,
    STUB = 2540000,
    PITCH = 2540000,
    CHARACTER = 1300000,
    GAP = 5080000,
    PAPER_MARGIN = 12700000,
    TITLE_BLOCK = 38100000,
    FIELD_STEP = 1905000,
    SHEET_MIN_WIDTH = 25400000,
    MAX_UNIT_PINS = 2048
};

typedef struct {
    const char *name;
    int64_t width;
    int64_t height;
} Paper;

static const Paper papers[] = {{"A4", 297000000, 210000000},
    {"A3", 420000000, 297000000}, {"A2", 594000000, 420000000},
    {"A1", 841000000, 594000000}, {"A0", 1189000000, 841000000}};

/* One connection of an item. net is a local net, or CP_SCHEM_NONE. */
typedef struct {
    int64_t x;
    int64_t y;
    unsigned angle;
    int net;
    bool no_connect;
    bool stacked;
    bool used;
    size_t pin;
    int graph;
} Contact;

typedef struct {
    const CpSchematic *design;
    const CpSchemSheet *sheet;
    CpLayout *out;
    CpSchemError *error;
    Contact contacts[MAX_UNIT_PINS];
    size_t contact_count;
    CpSchemBox cell;
    int64_t cursor_x;
    int64_t cursor_y;
    int64_t row_height;
    int64_t right;
} Placer;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Placer placer_state;

static int64_t text_width(const char *text)
{
    return ((int64_t)cp_schem_columns(text) + 1) * CHARACTER;
}

static void include(CpSchemBox *box, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    box->left = x < box->left ? x : box->left;
    box->right = x > box->right ? x : box->right;
    box->top = y < box->top ? y : box->top;
    box->bottom = y > box->bottom ? y : box->bottom;
}

static bool limit(const Placer *p)
{
    return cp_schem_limit(p->error, p->sheet->file);
}

/* Output of elements. Positions are relative to the item. */

static bool add_wire(Placer *p, const Contact *c, unsigned part,
                     const CpSchemBox *line)
{
    if (p->out->wire_count >= (size_t)CP_LAYOUT_MAX_WIRES) {
        return limit(p);
    }
    const CpLayoutWire wire = {{p->out->item_count, c->pin, part}, line->left,
        line->top, line->right, line->bottom};
    p->out->wires[p->out->wire_count] = wire;
    p->out->wire_count++;
    return true;
}

static bool add_point(Placer *p, const Contact *c, CpLayoutPoint *points,
                      size_t *count)
{
    size_t cap = points == p->out->junctions ? (size_t)CP_LAYOUT_MAX_WIRES
                                             : (size_t)CP_LAYOUT_MAX_LABELS;
    if (*count >= cap) {
        return limit(p);
    }
    const CpLayoutPoint point = {{p->out->item_count, c->pin, 0U}, c->x, c->y};
    points[*count] = point;
    *count += 1U;
    return true;
}

static bool add_label(Placer *p, const Contact *c, bool port)
{
    if (p->out->label_count >= (size_t)CP_LAYOUT_MAX_LABELS || c->net < 0) {
        return limit(p);
    }
    unsigned angle = (c->angle + 180U) % 360U;
    const CpLayoutLabel label = {{p->out->item_count, c->pin, port ? 1U : 0U},
        (size_t)c->net, c->x, c->y, angle, port};
    p->out->labels[p->out->label_count] = label;
    p->out->label_count++;
    int64_t width = text_width(p->design->nets[c->net].name)
        + (port ? 2 * (int64_t)CHARACTER : 0);
    int64_t dx = angle == 0U ? width : angle == 180U ? -width : 0;
    int64_t dy = angle == 270U ? width : angle == 90U ? -width : 0;
    include(&p->cell, c->x + dx, c->y + dy);
    include(&p->cell, c->x - CHARACTER, c->y - CHARACTER);
    include(&p->cell, c->x + CHARACTER, c->y + CHARACTER);
    return true;
}

/* angle points from the contact to the body, so the wire goes the other way. */
static Contact away(const Contact *c, int64_t distance)
{
    Contact end = *c;
    end.x += c->angle == 0U ? -distance : c->angle == 180U ? distance : 0;
    end.y += c->angle == 90U ? distance : c->angle == 270U ? -distance : 0;
    return end;
}

static bool wire_to(Placer *p, const Contact *from, const Contact *to,
                    unsigned part)
{
    const CpSchemBox line = {from->x, from->y, to->x, to->y};
    return add_wire(p, from, part, &line);
}

/* Contacts */

/* Pins at one point are one contact. Their connections must be equal. */
static bool stack_contact(const Placer *p, Contact *c, size_t index)
{
    Contact *item = &c[index];
    for (size_t k = 0U; k < index; ++k) {
        if (item->x != c[k].x || item->y != c[k].y || c[k].stacked) {
            continue;
        }
        if (item->net != c[k].net || item->no_connect != c[k].no_connect) {
            return cp_schem_refuse(p->error, "stacked_pins_conflict",
                p->design->graph.pins[item->graph].source_port_id,
                "A symbol has this pin and another pin at one point. The input must give both the same net, or leave both open with the same no-connect statement.");
        }
        item->stacked = true;
    }
    return true;
}

static bool stack_contacts(const Placer *p, Contact *c, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (!stack_contact(p, c, i)) {
            return false;
        }
    }
    return true;
}

static bool same_line(const Contact *a, const Contact *b)
{
    return (bool)(a->angle == b->angle && a->x == b->x && !b->stacked
                  && (a->angle == 0U || a->angle == 180U));
}

/* The next contact below on the same side. */
static size_t next_below(const Placer *p, size_t at)
{
    const Contact *c = &p->contacts[at];
    size_t best = p->contact_count;
    for (size_t i = 0U; i < p->contact_count; ++i) {
        const Contact *other = &p->contacts[i];
        if (same_line(c, other) && other->y > c->y
            && (best == p->contact_count || other->y < p->contacts[best].y)) {
            best = i;
        }
    }
    return best;
}

static bool joins(const Placer *p, size_t at, size_t below) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (below >= p->contact_count) {
        return false;
    }
    const Contact *a = &p->contacts[at];
    const Contact *b = &p->contacts[below];
    return (bool)(a->net >= 0 && a->net == b->net && !b->used
                  && b->y - a->y <= 2 * (int64_t)PITCH);
}

/* Join this pin to the pins below it with the same net. Each corner of three
 * wires has a junction. */
static bool put_bar(Placer *p, size_t first)
{
    size_t at = first;
    for (size_t step = 0U; step < p->contact_count; ++step) {
        size_t below = next_below(p, at);
        if (!joins(p, at, below)) {
            return true;
        }
        Contact *c = &p->contacts[at];
        Contact *next = &p->contacts[below];
        const Contact corner = away(c, STUB);
        const Contact end = away(next, STUB);
        next->used = true;
        if (!wire_to(p, next, &end, 0U) || !wire_to(p, &corner, &end, 1U)
            || !add_point(p, &corner, p->out->junctions,
                          &p->out->junction_count)) {
            return false;
        }
        at = below;
    }
    return true;
}

static bool put_contact(Placer *p, size_t at)
{
    Contact *c = &p->contacts[at];
    if (c->stacked || c->used) {
        return true;
    }
    if (c->no_connect) {
        return add_point(p, c, p->out->no_connects, &p->out->no_connect_count);
    }
    if (c->net < 0) {
        return true;
    }
    c->used = true;
    bool bar = (bool)((c->angle == 0U || c->angle == 180U)
                      && joins(p, at, next_below(p, at)));
    const Contact corner = away(c, STUB);
    const Contact end = bar ? away(&corner, GRID) : corner;
    if (!wire_to(p, c, &corner, 0U)
        || (bar && !wire_to(p, &corner, &end, 2U))) {
        return false;
    }
    return (bool)(add_label(p, &end, false) && (!bar || put_bar(p, at)));
}

static int compare_contacts(const Contact *a, const Contact *b)
{
    if (a->y != b->y) {
        return a->y < b->y ? -1 : 1;
    }
    if (a->x != b->x) {
        return a->x < b->x ? -1 : 1;
    }
    return a->pin < b->pin ? -1 : 1;
}

/* From the top to the bottom, so that a bar starts at its highest pin. */
static bool put_contacts(Placer *p)
{
    for (size_t i = 1U; i < p->contact_count; ++i) {
        const Contact item = p->contacts[i];
        size_t at = i;
        while (at > 0U && compare_contacts(&p->contacts[at - 1U], &item) > 0) {
            p->contacts[at] = p->contacts[at - 1U];
            at--;
        }
        p->contacts[at] = item;
    }
    if (!stack_contacts(p, p->contacts, p->contact_count)) {
        return false;
    }
    for (size_t i = 0U; i < p->contact_count; ++i) {
        include(&p->cell, p->contacts[i].x, p->contacts[i].y);
        if (!put_contact(p, i)) {
            return false;
        }
    }
    return true;
}

/* Placement of one cell */

typedef struct {
    size_t wire;
    size_t junction;
    size_t no_connect;
    size_t label;
} Mark;

static Mark mark(const CpLayout *out)
{
    const Mark m = {out->wire_count, out->junction_count,
                    out->no_connect_count, out->label_count};
    return m;
}

static void move(CpLayout *out, const Mark *from, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = from->wire; i < out->wire_count; ++i) {
        out->wires[i].x1 += x;
        out->wires[i].x2 += x;
        out->wires[i].y1 += y;
        out->wires[i].y2 += y;
    }
    for (size_t i = from->junction; i < out->junction_count; ++i) {
        out->junctions[i].x += x;
        out->junctions[i].y += y;
    }
    for (size_t i = from->no_connect; i < out->no_connect_count; ++i) {
        out->no_connects[i].x += x;
        out->no_connects[i].y += y;
    }
    for (size_t i = from->label; i < out->label_count; ++i) {
        out->labels[i].x += x;
        out->labels[i].y += y;
    }
}

/* The next grid position at or after the value. */
static int64_t on_grid(int64_t value)
{
    int64_t steps = value / PITCH;
    return (steps * PITCH < value ? steps + 1 : steps) * PITCH;
}

static bool put_cell(Placer *p, const Mark *from, CpLayoutItem *item)
{
    int64_t width = p->cell.right - p->cell.left + GAP;
    int64_t height = p->cell.bottom - p->cell.top + GAP;
    if (p->out->item_count >= (size_t)CP_LAYOUT_MAX_ITEMS) {
        return limit(p);
    }
    if (p->cursor_x > PAPER_MARGIN && p->cursor_x + width > p->right) {
        p->cursor_x = PAPER_MARGIN;
        p->cursor_y += p->row_height;
        p->row_height = 0;
    }
    item->x = on_grid(p->cursor_x - p->cell.left);
    item->y = on_grid(p->cursor_y - p->cell.top);
    item->text_x += item->x;
    item->text_y += item->y;
    move(p->out, from, item->x, item->y);
    p->out->items[p->out->item_count] = *item;
    p->out->item_count++;
    p->cursor_x = item->x + p->cell.right + GAP;
    height += PITCH;
    p->row_height = height > p->row_height ? height : p->row_height;
    return (bool)(width <= p->right - PAPER_MARGIN);
}

/* The fields are above the cell. */
static void put_fields(Placer *p, CpLayoutItem *item, const char *longest)
{
    item->text_x = p->cell.left;
    item->text_y = p->cell.top - 2 * (int64_t)FIELD_STEP;
    include(&p->cell, item->text_x + text_width(longest),
            item->text_y - FIELD_STEP);
}

static void start_cell(Placer *p, const CpSchemBox *box)
{
    p->cell = *box;
    p->contact_count = 0U;
}

/* Symbols */

static bool add_pin(Placer *p, size_t component, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = p->design;
    const CpSchemPart *part = &d->parts[d->components[component].part];
    const CpSchemSymbolPin *pin =
        &d->symbol_pins[part->symbol_pin_start + index];
    int graph = cp_schem_graph_pin(d, component,
                                   d->record_pins[pin->record].number);
    if (graph < 0 || p->contact_count >= (size_t)MAX_UNIT_PINS) {
        return limit(p);
    }
    int net = d->graph.pins[graph].net_index;
    Contact *c = &p->contacts[p->contact_count];
    cp_zero_bytes(c, sizeof *c);
    c->x = pin->x;
    c->y = -pin->y;
    c->angle = pin->angle;
    c->net = net < 0 ? CP_SCHEM_NONE
                     : cp_schem_local_net(d, p->sheet, (size_t)net);
    c->no_connect = d->no_connect[graph];
    c->pin = index;
    c->graph = graph;
    p->contact_count++;
    return (bool)(net < 0 || c->net >= 0 || limit(p));
}

static bool place_unit(Placer *p, size_t component, unsigned unit)
{
    const CpSchematic *d = p->design;
    const CpSchemComponent *c = &d->components[component];
    const CpSchemPart *part = &d->parts[c->part];
    const Mark from = mark(p->out);
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_UNIT;
    item.index = component;
    item.unit = unit;
    start_cell(p, &part->box);
    for (size_t i = 0U; i < part->symbol_pin_count; ++i) {
        unsigned own = d->symbol_pins[part->symbol_pin_start + i].unit;
        if ((own == 0U || own == unit) && !add_pin(p, component, i)) {
            return false;
        }
    }
    if (!put_contacts(p)) {
        return false;
    }
    put_fields(p, &item, c->value);
    return put_cell(p, &from, &item);
}

/* Components of the first instance, in the natural order of their names. */
static size_t next_component(const Placer *p, int last)
{
    const CpSchematic *d = p->design;
    size_t best = d->graph.component_count;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (d->components[i].instance != p->sheet->first) {
            continue;
        }
        const char *name = d->components[i].reference;
        bool after = (bool)(last < 0 || cp_natural_compare(name,
            d->components[last].reference) > 0);
        if (after && (best == d->graph.component_count
                      || cp_natural_compare(name,
                            d->components[best].reference) < 0)) {
            best = i;
        }
    }
    return best;
}

static bool place_units(Placer *p, size_t component)
{
    const CpSchematic *d = p->design;
    const CpSchemPart *part = &d->parts[d->components[component].part];
    for (unsigned u = 1U; u <= part->unit_count; ++u) {
        if (!place_unit(p, component, u)) {
            return false;
        }
    }
    return true;
}

static bool place_components(Placer *p)
{
    const CpSchematic *d = p->design;
    int last = CP_SCHEM_NONE;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        size_t at = next_component(p, last);
        if (at >= d->graph.component_count) {
            return true;
        }
        if (!place_units(p, at)) {
            return false;
        }
        last = (int)at;
    }
    return true;
}

/* Child sheets */

int cp_layout_sheet_pin(const CpSchematic *design, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t index, size_t *port)
{
    const CpSchemInstance *child = &design->instances[instance];
    const CpSchemSheet *sheet = &design->sheets[child->sheet];
    const CpSchemSheet *parent =
        &design->sheets[design->instances[child->parent].sheet];
    size_t found = 0U;
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        const CpSchemLocalNet *net = &design->nets[sheet->net_start + i];
        if (!net->port) {
            continue;
        }
        if (found == index) {
            int own = child->net_of[net->net];
            *port = sheet->net_start + i;
            return own < 0 ? CP_SCHEM_NONE
                : cp_schem_local_net(design, parent, (size_t)own);
        }
        found++;
    }
    return CP_SCHEM_NONE;
}

static bool place_sheet(Placer *p, size_t instance)
{
    const CpSchematic *d = p->design;
    const Mark from = mark(p->out);
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_SHEET;
    item.index = instance;
    item.width = SHEET_MIN_WIDTH;
    size_t port = 0U;
    const CpSchemBox empty = {0, 0, 0, 0};
    start_cell(p, &empty);
    for (size_t i = 0U; i < (size_t)MAX_UNIT_PINS; ++i) {
        int net = cp_layout_sheet_pin(d, instance, i, &port);
        if (net < 0) {
            break;
        }
        int64_t width = text_width(d->nets[port].name) + 4 * (int64_t)PITCH;
        item.width = width > item.width ? on_grid(width) : item.width;
        Contact *c = &p->contacts[p->contact_count];
        cp_zero_bytes(c, sizeof *c);
        c->y = ((int64_t)i + 1) * PITCH;
        c->net = net;
        c->pin = i;
        p->contact_count++;
    }
    item.height = ((int64_t)p->contact_count + 1) * PITCH;
    include(&p->cell, item.width, item.height + 2 * (int64_t)FIELD_STEP);
    const char *file = d->sheets[d->instances[instance].sheet].file;
    include(&p->cell, text_width(file) + 6 * (int64_t)PITCH, 0);
    if (!put_contacts(p)) {
        return false;
    }
    include(&p->cell, 0, -2 * (int64_t)FIELD_STEP);
    return put_cell(p, &from, &item);
}

static bool place_sheets(Placer *p)
{
    const CpSchematic *d = p->design;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        if (d->instances[i].parent == (int)p->sheet->first
            && !place_sheet(p, i)) {
            return false;
        }
    }
    return true;
}

/* Ports and power flags */

static bool place_port(Placer *p, size_t net)
{
    const Mark from = mark(p->out);
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_PORT;
    item.index = net;
    const CpSchemBox empty = {0, 0, 0, 0};
    start_cell(p, &empty);
    Contact c;
    cp_zero_bytes(&c, sizeof c);
    c.net = (int)net;
    c.angle = 180U;
    const Contact end = away(&c, 2 * (int64_t)STUB);
    Contact outside = c;
    outside.angle = 0U;
    return (bool)(wire_to(p, &c, &end, 0U) && add_label(p, &end, false)
                  && add_label(p, &outside, true) && put_cell(p, &from, &item));
}

static bool place_flag(Placer *p, size_t net)
{
    const CpSchematic *d = p->design;
    const CpSchemPart *part = &d->parts[d->part_count];
    const CpSchemSymbolPin *pin = &d->symbol_pins[part->symbol_pin_start];
    const Mark from = mark(p->out);
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_FLAG;
    item.index = net;
    item.unit = 1U;
    start_cell(p, &part->box);
    Contact *c = &p->contacts[0];
    cp_zero_bytes(c, sizeof *c);
    c->x = pin->x;
    c->y = -pin->y;
    c->angle = pin->angle;
    c->net = (int)net;
    p->contact_count = 1U;
    if (!put_contacts(p)) {
        return false;
    }
    put_fields(p, &item, "PWR_FLAG");
    return put_cell(p, &from, &item);
}

static bool place_nets(Placer *p, bool flags)
{
    const CpSchematic *d = p->design;
    for (size_t i = 0U; i < p->sheet->net_count; ++i) {
        size_t net = p->sheet->net_start + i;
        bool wanted = flags ? d->nets[net].power_flag : d->nets[net].port;
        if (wanted && !(flags ? place_flag(p, net) : place_port(p, net))) {
            return false;
        }
    }
    return true;
}

static void new_row(Placer *p)
{
    p->cursor_x = PAPER_MARGIN;
    p->cursor_y += p->row_height;
    p->row_height = 0;
}

static bool place_all(Placer *p)
{
    if (!place_sheets(p)) {
        return false;
    }
    new_row(p);
    if (!place_nets(p, false)) {
        return false;
    }
    new_row(p);
    if (!place_components(p)) {
        return false;
    }
    new_row(p);
    if (!place_nets(p, true)) {
        return false;
    }
    new_row(p);
    return true;
}

/* Try each paper from the smallest. The positions depend only on the design. */
bool cp_layout_sheet(const CpSchematic *design, size_t sheet, CpLayout *layout,
                     CpSchemError *error)
{
    if (design == NULL || layout == NULL || error == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    Placer *p = &placer_state;
    for (size_t i = 0U; i < sizeof papers / sizeof papers[0]; ++i) {
        cp_zero_bytes(p, sizeof *p);
        p->design = design;
        p->sheet = &design->sheets[sheet];
        p->out = layout;
        p->error = error;
        p->cursor_x = PAPER_MARGIN;
        p->cursor_y = PAPER_MARGIN;
        p->right = papers[i].width - PAPER_MARGIN;
        layout->paper = papers[i].name;
        layout->paper_width = papers[i].width;
        layout->paper_height = papers[i].height;
        layout->item_count = 0U;
        layout->wire_count = 0U;
        layout->junction_count = 0U;
        layout->no_connect_count = 0U;
        layout->label_count = 0U;
        if (place_all(p) && p->cursor_y <= papers[i].height - TITLE_BLOCK) {
            return true;
        }
        if (error->error.status != CP_STATUS_OK) {
            return false;
        }
    }
    return cp_schem_refuse(error, "sheet_too_large",
        design->sheets[sheet].file,
        "The symbols do not fit on the largest paper. Divide the group into smaller groups.");
}
