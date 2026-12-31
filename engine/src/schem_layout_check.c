#include "schem_layout_parts.h"
#include "text.h"

/* The rules of the approved style, checked on the finished layout. This file
 * does not know how a style selected the positions. */

enum {
    CHARACTER = 1300000,
    LINE_HEIGHT = 2070000,
    TEXT_ABOVE = 2032000,
    HALF_TEXT = 952500,
    FIELD_STEP = 1905000,
    PIN_TEXT = 1524000,
    PIN_HALF = 254000,
    MAX_AREAS = CP_LAYOUT_MAX_AREAS,
    MAX_CONTACTS = CP_LAYOUT_MAX_PINS
};

typedef enum { AREA_BODY = 0, AREA_PIN = 1, AREA_TEXT = 2 } AreaKind;

/* item is the item of a body or a field, or CP_SCHEM_NONE. */
typedef struct {
    CpSchemBox box;
    AreaKind kind;
    int item;
    const char *name;
} Area;

/* The end of a pin of a symbol, a power flag or a child sheet. */
typedef struct {
    int64_t x;
    int64_t y;
    int net;
    size_t item;
    const char *name;
} Contact;

typedef struct {
    const CpSchematic *design;
    const CpLayout *layout;
    CpSchemError *error;
    size_t sheet;
    Area areas[MAX_AREAS];
    size_t area_count;
    Contact contacts[MAX_CONTACTS];
    size_t contact_count;
    int nets[CP_LAYOUT_MAX_WIRES];
    /* The wires of one piece have one first wire. named is for that wire. */
    size_t before[CP_LAYOUT_MAX_WIRES];
    bool named[CP_LAYOUT_MAX_WIRES];
} Checker;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Checker checker_state;

static bool refuse(const Checker *c, const char *reason, const char *subject,
                   const char *message)
{
    return cp_schem_refuse(c->error, reason, subject, message);
}

/* Areas */

static CpSchemBox moved(const CpSchemBox *box, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox out = {box->left + x, box->top + y, box->right + x,
                            box->bottom + y};
    return out;
}

static const CpSchemPart *part_of(const CpSchematic *design,
                                  const CpLayoutItem *item)
{
    return &design->parts[item->kind == CP_ITEM_FLAG
        ? design->part_count : design->components[item->index].part];
}

static bool own_pin(const CpLayoutItem *item, const CpSchemSymbolPin *pin)
{
    return (bool)(pin->unit == 0U || pin->unit == item->unit);
}

/* A box with right below left has no area. */
static CpSchemBox joined(const CpSchemBox *a, const CpSchemBox *b)
{
    if (a->left > a->right || b->left > b->right) {
        return a->left > a->right ? *b : *a;
    }
    const CpSchemBox box = {a->left < b->left ? a->left : b->left,
        a->top < b->top ? a->top : b->top,
        a->right > b->right ? a->right : b->right,
        a->bottom > b->bottom ? a->bottom : b->bottom};
    return box;
}

/* A child sheet has its frame. A port has no width. */
static CpSchemBox frame_box(const CpLayoutItem *item)
{
    const CpSchemBox box = {item->x, item->y, item->x + item->width,
                            item->y + item->height};
    return box;
}

static bool has_frame(const CpLayoutItem *item)
{
    return (bool)(item->kind == CP_ITEM_SHEET || item->kind == CP_ITEM_PORT);
}

CpSchemBox cp_layout_body_box(const CpSchematic *design, const CpLayoutItem *item)
{
    if (has_frame(item)) {
        return frame_box(item);
    }
    const CpSchemPart *part = part_of(design, item);
    const CpSchemBox box = joined(&part->bodies[0], &part->bodies[item->unit]);
    return box.left > box.right ? box : moved(&box, item->x, item->y);
}

CpSchemBox cp_layout_item_box(const CpSchematic *design, const CpLayoutItem *item)
{
    if (has_frame(item)) {
        return frame_box(item);
    }
    const CpSchemPart *part = part_of(design, item);
    CpSchemBox box = cp_layout_body_box(design, item);
    for (size_t i = 0U; i < part->symbol_pin_count; ++i) {
        const CpSchemSymbolPin *pin =
            &design->symbol_pins[part->symbol_pin_start + i];
        const CpSchemBox end = {item->x + pin->x, item->y - pin->y,
                                item->x + pin->x, item->y - pin->y};
        if (own_pin(item, pin)) {
            box = joined(&box, &end);
        }
    }
    return box;
}

CpSchemBox cp_layout_label_box(const CpSchematic *design,
                               const CpLayoutLabel *label)
{
    const char *name = design->nets[label->net].name;
    int64_t length = cp_layout_text_width(name)
        + (label->port ? 2 * (int64_t)CHARACTER : 0);
    int64_t above = label->port ? HALF_TEXT : TEXT_ABOVE;
    int64_t below = label->port ? HALF_TEXT : 0;
    CpSchemBox box = {0, -above, length, below};
    if (label->angle == 180U) {
        box.left = -length;
        box.right = 0;
    } else if (label->angle != 0U) {
        box.left = -above;
        box.right = below;
        box.top = label->angle == 90U ? -length : 0;
        box.bottom = label->angle == 90U ? 0 : length;
    }
    return moved(&box, label->x, label->y);
}

CpSchemBox cp_layout_text_box(const CpLayoutText *text)
{
    int64_t lines = 1;
    int64_t columns = 0;
    int64_t widest = 0;
    for (size_t i = 0U; text->text[i] != '\0'; ++i) {
        unsigned char byte = (unsigned char)text->text[i];
        if (byte == (unsigned char)'\n') {
            lines++;
            columns = 0;
        } else if ((byte & 0xC0U) != 0x80U) {
            columns++;
        }
        widest = columns > widest ? columns : widest;
    }
    const CpSchemBox box = {0, 0,
        widest * CHARACTER / 1000 * (text->size / 1270),
        lines * LINE_HEIGHT / 1000 * (text->size / 1270)};
    return moved(&box, text->x, text->y);
}

static bool add_area(Checker *c, const CpSchemBox *box, AreaKind kind, int item, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *name)
{
    if (c->area_count >= (size_t)MAX_AREAS) {
        return cp_schem_limit(c->error, c->design->sheets[c->sheet].file);
    }
    const Area area = {*box, kind, item, name};
    c->areas[c->area_count] = area;
    c->area_count++;
    return true;
}

static const char *item_name(const Checker *c, const CpLayoutItem *item)
{
    const CpSchematic *d = c->design;
    if (item->kind == CP_ITEM_UNIT) {
        return d->components[item->index].reference;
    }
    return item->kind == CP_ITEM_SHEET
        ? cp_schem_instance_name(d, &d->instances[item->index])
        : d->nets[item->index].name;
}

static bool add_field(Checker *c, size_t index, int64_t line, // NOLINT(bugprone-easily-swappable-parameters)
                      int64_t width)
{
    const CpLayoutItem *item = &c->layout->items[index];
    int64_t y = item->text_y + line * FIELD_STEP;
    const CpSchemBox box = {item->text_x, y - HALF_TEXT,
        item->text_x + width - CHARACTER, y + HALF_TEXT};
    return add_area(c, &box, AREA_TEXT, (int)index, item_name(c, item));
}

/* The line of a pin from its end to the body, with the space of its number. */
static CpSchemBox stem(const CpSchemBox *body, const CpSchemSymbolPin *pin,
                       int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (pin->angle == 0U || pin->angle == 180U) {
        const CpSchemBox flat = {pin->angle == 0U ? x : body->right,
            y - PIN_TEXT, pin->angle == 0U ? body->left : x, y + PIN_HALF};
        return flat;
    }
    const CpSchemBox steep = {x - PIN_TEXT,
        pin->angle == 90U ? body->bottom : y, x + PIN_HALF,
        pin->angle == 90U ? y : body->top};
    return steep;
}

static bool add_body(Checker *c, size_t index, const char *name)
{
    const CpLayoutItem *item = &c->layout->items[index];
    const CpSchemBox body = cp_layout_body_box(c->design, item);
    if (body.left > body.right) {
        return true;
    }
    if (!add_area(c, &body, AREA_BODY, (int)index, name)) {
        return false;
    }
    const CpSchemPart *part =
        item->kind == CP_ITEM_SHEET ? NULL : part_of(c->design, item);
    size_t count = part == NULL ? 0U : part->symbol_pin_count;
    for (size_t i = 0U; i < count; ++i) {
        const CpSchemSymbolPin *pin =
            &c->design->symbol_pins[part->symbol_pin_start + i];
        const CpSchemBox line = stem(&body, pin, item->x + pin->x,
                                     item->y - pin->y);
        if (own_pin(item, pin) && !pin->hidden && line.left < line.right
            && line.top < line.bottom
            && !add_area(c, &line, AREA_PIN, (int)index, name)) {
            return false;
        }
    }
    return true;
}

static bool add_item(Checker *c, size_t index)
{
    const CpLayoutItem *item = &c->layout->items[index];
    const char *name = item_name(c, item);
    CpSchemBox box = cp_layout_item_box(c->design, item);
    if (item->kind == CP_ITEM_PORT) {
        return true;
    }
    if (!add_body(c, index, name)) {
        return false;
    }
    if (item->kind == CP_ITEM_UNIT) {
        const CpSchemComponent *k = &c->design->components[item->index];
        return (bool)(add_field(c, index, 0, cp_layout_reference_width(
                                    c->design, c->sheet, item->index))
                      && add_field(c, index, 1, cp_layout_text_width(k->value)));
    }
    if (item->kind == CP_ITEM_FLAG) {
        return add_field(c, index, 1, cp_layout_text_width("PWR_FLAG"));
    }
    const CpSchemInstance *child = &c->design->instances[item->index];
    const CpSchemBox above = {box.left, box.top - 3 * (int64_t)HALF_TEXT,
        box.left + cp_layout_text_width(name), box.top};
    const CpSchemBox below = {box.left, box.bottom,
        box.left + cp_layout_text_width(c->design->sheets[child->sheet].file),
        box.bottom + 3 * (int64_t)HALF_TEXT};
    return (bool)(add_area(c, &above, AREA_TEXT, (int)index, name)
                  && add_area(c, &below, AREA_TEXT, (int)index, name));
}

static bool add_contact(Checker *c, const CpLayoutOwner *owner, int64_t x, // NOLINT(bugprone-easily-swappable-parameters)
                        int64_t y)
{
    if (c->contact_count >= (size_t)MAX_CONTACTS) {
        return cp_schem_limit(c->error, c->design->sheets[c->sheet].file);
    }
    const Contact contact = {x, y,
        cp_layout_owner_net(c->design, c->sheet, c->layout, owner),
        owner->item, item_name(c, &c->layout->items[owner->item])};
    c->contacts[c->contact_count] = contact;
    c->contact_count++;
    return true;
}

static bool add_item_contacts(Checker *c, size_t index)
{
    const CpLayoutItem *item = &c->layout->items[index];
    if (item->kind != CP_ITEM_UNIT && item->kind != CP_ITEM_FLAG) {
        return true;
    }
    const CpSchemPart *part = part_of(c->design, item);
    for (size_t i = 0U; i < part->symbol_pin_count; ++i) {
        const CpSchemSymbolPin *pin =
            &c->design->symbol_pins[part->symbol_pin_start + i];
        const CpLayoutOwner owner = {index, i, 0U};
        if (own_pin(item, pin) && !add_contact(c, &owner, item->x + pin->x,
                                               item->y - pin->y)) {
            return false;
        }
    }
    return true;
}

static bool collect_contacts(Checker *c)
{
    const CpLayout *l = c->layout;
    for (size_t i = 0U; i < l->item_count; ++i) {
        if (!add_item_contacts(c, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < l->sheet_pin_count; ++i) {
        const CpLayoutSheetPin *pin = &l->sheet_pins[i];
        const CpLayoutOwner owner = {pin->item, pin->pin, 0U};
        if (!add_contact(c, &owner, pin->x, pin->y)) {
            return false;
        }
    }
    return true;
}

static bool collect(Checker *c)
{
    const CpLayout *l = c->layout;
    for (size_t i = 0U; i < l->item_count; ++i) {
        if (!add_item(c, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        const CpSchemBox box = cp_layout_label_box(c->design, &l->labels[i]);
        if (!add_area(c, &box, AREA_TEXT, CP_SCHEM_NONE,
                      c->design->nets[l->labels[i].net].name)) {
            return false;
        }
    }
    for (size_t i = 0U; i < l->text_count; ++i) {
        const CpSchemBox box = cp_layout_text_box(&l->texts[i]);
        if (!add_area(c, &box, AREA_TEXT, CP_SCHEM_NONE, l->texts[i].text)) {
            return false;
        }
    }
    for (size_t i = 0U; i < l->wire_count; ++i) {
        c->nets[i] = cp_layout_owner_net(c->design, c->sheet, l,
                                         &l->wires[i].owner);
    }
    return true;
}

/* A common edge is not an overlap. */
static bool overlap(const CpSchemBox *a, const CpSchemBox *b)
{
    return (bool)(a->left < b->right && b->left < a->right
                  && a->top < b->bottom && b->top < a->bottom);
}

static CpSchemBox wire_box(const CpLayoutWire *w)
{
    const CpSchemBox box = {w->x1 < w->x2 ? w->x1 : w->x2,
        w->y1 < w->y2 ? w->y1 : w->y2, w->x1 < w->x2 ? w->x2 : w->x1,
        w->y1 < w->y2 ? w->y2 : w->y1};
    return box;
}

static bool on_page(const Checker *c, const CpSchemBox *box)
{
    const CpLayoutFrame *f = &c->layout->frame;
    return (bool)(box->left >= f->page.left && box->top >= f->page.top
                  && box->right <= f->page.right
                  && box->bottom <= f->page.bottom
                  && !overlap(box, &f->title_block));
}

static bool check_page(const Checker *c)
{
    static const char message[] =
        "An element is outside the page or in the title block. Use a larger paper or divide the sheet. Copperline does not make the text smaller.";
    for (size_t i = 0U; i < c->area_count; ++i) {
        if (!on_page(c, &c->areas[i].box)) {
            return refuse(c, "layout_off_page", c->areas[i].name, message);
        }
    }
    for (size_t i = 0U; i < c->layout->wire_count; ++i) {
        const CpSchemBox box = wire_box(&c->layout->wires[i]);
        if (!on_page(c, &box)) {
            return refuse(c, "layout_off_page",
                c->nets[i] < 0 ? c->design->sheets[c->sheet].file
                               : c->design->nets[c->nets[i]].name, message);
        }
    }
    return true;
}

/* The body and the pins of one item belong together. */
static bool covers(const Area *a, const Area *b)
{
    bool same = (bool)(a->item >= 0 && a->item == b->item
                       && a->kind != AREA_TEXT && b->kind != AREA_TEXT);
    return (bool)(!same && overlap(&a->box, &b->box));
}

/* The first area before the index that overlaps this one, or the index. */
static size_t covered(const Checker *c, size_t index)
{
    size_t k = 0U;
    while (k < index && !covers(&c->areas[index], &c->areas[k])) {
        k++;
    }
    return k;
}

static bool check_areas(const Checker *c)
{
    for (size_t i = 0U; i < c->area_count; ++i) {
        if (covered(c, i) < i) {
            return refuse(c, "layout_overlap", c->areas[i].name,
                "A symbol, a field, a label or a text covers another one.");
        }
    }
    return true;
}

/* A wire can end at the edge of a body or follow it, but it does not go through
 * it. A wire is a line, so only its position strictly inside counts. */
static bool goes_through(const CpSchemBox *wire, const Area *area)
{
    return overlap(wire, &area->box);
}

static bool check_wire_areas(const Checker *c)
{
    for (size_t i = 0U; i < c->layout->wire_count; ++i) {
        const CpSchemBox wire = wire_box(&c->layout->wires[i]);
        size_t k = 0U;
        while (k < c->area_count && !goes_through(&wire, &c->areas[k])) {
            k++;
        }
        if (k < c->area_count) {
            return refuse(c, "layout_overlap", c->areas[k].name,
                "A wire goes through a symbol, a field, a label or a text.");
        }
    }
    return true;
}

/* Contacts */

static bool inside(const CpSchemBox *wire, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(x >= wire->left && x <= wire->right && y >= wire->top
                  && y <= wire->bottom);
}

static const char *net_name(const Checker *c, int net)
{
    return net < 0 ? c->design->sheets[c->sheet].file
                   : c->design->nets[net].name;
}

/* The two wires have one or more common points. */
static bool wires_meet(const CpSchemBox *a, const CpSchemBox *b)
{
    return (bool)(a->left <= b->right && b->left <= a->right
                  && a->top <= b->bottom && b->top <= a->bottom);
}

static bool horizontal(const CpSchemBox *wire)
{
    return (bool)(wire->top == wire->bottom);
}

/* The two wires cross, and neither one ends at the other one. */
static bool crosses(const CpSchemBox *flat, const CpSchemBox *steep) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(flat->left < steep->left && steep->left < flat->right
                  && steep->top < flat->top && flat->top < steep->bottom);
}

/* The mark is less than one grid step from the crossing. */
static bool near(int64_t dx, int64_t dy) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(dx < CP_LAYOUT_GRID && -dx < CP_LAYOUT_GRID
                  && dy < CP_LAYOUT_GRID && -dy < CP_LAYOUT_GRID);
}

static bool near_mark(const Checker *c, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpLayout *l = c->layout;
    for (size_t i = 0U; i < c->contact_count; ++i) {
        if (near(c->contacts[i].x - x, c->contacts[i].y - y)) {
            return true;
        }
    }
    for (size_t i = 0U; i < l->junction_count; ++i) {
        if (near(l->junctions[i].x - x, l->junctions[i].y - y)) {
            return true;
        }
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        if (near(l->labels[i].x - x, l->labels[i].y - y)) {
            return true;
        }
    }
    return false;
}

/* A crossing of two nets is clear when both wires continue for one grid step
 * or more on each side, and no pin, label or junction is near it. */
static bool clear_crossing(const Checker *c, const CpSchemBox *flat, // NOLINT(bugprone-easily-swappable-parameters)
                           const CpSchemBox *steep)
{
    return (bool)(steep->left - flat->left >= CP_LAYOUT_GRID
                  && flat->right - steep->left >= CP_LAYOUT_GRID
                  && flat->top - steep->top >= CP_LAYOUT_GRID
                  && steep->bottom - flat->top >= CP_LAYOUT_GRID
                  && !near_mark(c, steep->left, flat->top));
}

static size_t piece_of(const Checker *c, size_t wire)
{
    size_t at = wire;
    while (c->before[at] != at) {
        at = c->before[at];
    }
    return at;
}

static void join_pieces(Checker *c, size_t i, size_t k) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t a = piece_of(c, i);
    const size_t b = piece_of(c, k);
    const size_t first = a < b ? a : b;
    c->before[a] = first;
    c->before[b] = first;
    /* Short lists keep the search short. */
    c->before[i] = first;
    c->before[k] = first;
}

static bool check_pair(Checker *c, size_t i, size_t k) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox a = wire_box(&c->layout->wires[i]);
    const CpSchemBox b = wire_box(&c->layout->wires[k]);
    if (!wires_meet(&a, &b)) {
        return true;
    }
    const CpSchemBox *flat = horizontal(&a) ? &a : &b;
    const CpSchemBox *steep = horizontal(&a) ? &b : &a;
    bool same = (bool)(c->nets[i] == c->nets[k]);
    if (horizontal(&a) == horizontal(&b) || !crosses(flat, steep)) {
        if (same) {
            join_pieces(c, i, k);
        }
        return (bool)(same || refuse(c, "layout_contact",
            net_name(c, c->nets[i]), "Wires of two nets touch."));
    }
    if (same) {
        return refuse(c, "layout_crossing", net_name(c, c->nets[i]),
            "Two wires of one net cross. Use two separate T junctions.");
    }
    return (bool)(clear_crossing(c, flat, steep)
                  || refuse(c, "layout_crossing", net_name(c, c->nets[i]),
        "The crossing of two nets is too near to the end of a wire, a pin, a label or a junction."));
}

static bool check_wires(Checker *c)
{
    bool good = true;
    for (size_t i = 0U; i < c->layout->wire_count && good; ++i) {
        const CpSchemBox box = wire_box(&c->layout->wires[i]);
        c->before[i] = i;
        c->named[i] = false;
        if ((box.left == box.right) == (box.top == box.bottom)) {
            return refuse(c, "layout_wire", net_name(c, c->nets[i]),
                "A wire has no length, or it is not horizontal or vertical.");
        }
        for (size_t k = 0U; k < i && good; ++k) {
            good = check_pair(c, i, k);
        }
    }
    return good;
}

/* The number of wires that leave a point: a wire that goes through counts two
 * times. */
static size_t arms_at(const Checker *c, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t count = 0U;
    for (size_t i = 0U; i < c->layout->wire_count; ++i) {
        const CpLayoutWire *w = &c->layout->wires[i];
        const CpSchemBox box = wire_box(w);
        bool end = (bool)((w->x1 == x && w->y1 == y)
                          || (w->x2 == x && w->y2 == y));
        count += !inside(&box, x, y) ? 0U : end ? 1U : 2U;
    }
    return count;
}

static bool has_junction(const Checker *c, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpLayout *l = c->layout;
    size_t i = 0U;
    while (i < l->junction_count
           && (l->junctions[i].x != x || l->junctions[i].y != y)) {
        i++;
    }
    return (bool)(i < l->junction_count);
}

/* Three wires at one point need a junction, and four are not permitted. */
static bool check_node(const Checker *c, int net, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t arms = arms_at(c, x, y);
    if (arms > 3U) {
        return refuse(c, "layout_crossing", net_name(c, net),
            "Four wires meet at one point. Use two separate T junctions.");
    }
    return (bool)(arms < 3U || has_junction(c, x, y)
                  || refuse(c, "layout_contact", net_name(c, net),
        "Three wires meet at one point without a junction."));
}

static bool check_nodes(const Checker *c)
{
    for (size_t i = 0U; i < c->layout->wire_count; ++i) {
        const CpLayoutWire *w = &c->layout->wires[i];
        if (!check_node(c, c->nets[i], w->x1, w->y1)
            || !check_node(c, c->nets[i], w->x2, w->y2)) {
            return false;
        }
    }
    return true;
}

/* The point belongs to this net, or to no net for an open pin. */
static bool check_point(const Checker *c, int net, int64_t x, int64_t y, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *name)
{
    for (size_t i = 0U; i < c->layout->wire_count; ++i) {
        const CpSchemBox box = wire_box(&c->layout->wires[i]);
        if (inside(&box, x, y) && (net < 0 || c->nets[i] != net)) {
            return refuse(c, "layout_contact", name,
                "A wire touches a pin or a label of another net.");
        }
    }
    return true;
}

/* Pins of two items at one point connect, also without a wire. */
static bool check_pins(const Checker *c, size_t index)
{
    const Contact *a = &c->contacts[index];
    for (size_t i = 0U; i < index; ++i) {
        const Contact *b = &c->contacts[i];
        if (a->x == b->x && a->y == b->y && a->item != b->item
            && (a->net < 0 || a->net != b->net)) {
            return refuse(c, "layout_contact", a->name,
                "Pins of two symbols touch, and they are not on one net.");
        }
    }
    return check_point(c, a->net, a->x, a->y, a->name);
}

static bool check_points(const Checker *c)
{
    const CpLayout *l = c->layout;
    for (size_t i = 0U; i < c->contact_count; ++i) {
        if (!check_pins(c, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        if (!check_point(c, (int)l->labels[i].net, l->labels[i].x,
                         l->labels[i].y,
                         c->design->nets[l->labels[i].net].name)) {
            return false;
        }
    }
    return true;
}

/* Names */

/* A wire at the point, or the wire count. */
static size_t wire_at(const Checker *c, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (i < c->layout->wire_count) {
        const CpSchemBox box = wire_box(&c->layout->wires[i]);
        if (inside(&box, x, y)) {
            return i;
        }
        i++;
    }
    return i;
}

/* A label of the sheet gives a wire its net, so each piece at a pin of a
 * component needs one. */
static bool check_names(Checker *c)
{
    const CpLayout *l = c->layout;
    for (size_t i = 0U; i < l->label_count; ++i) {
        const size_t wire = l->labels[i].port ? l->wire_count
            : wire_at(c, l->labels[i].x, l->labels[i].y);
        if (wire < l->wire_count) {
            c->named[piece_of(c, wire)] = true;
        }
    }
    for (size_t i = 0U; i < c->contact_count; ++i) {
        const Contact *pin = &c->contacts[i];
        const size_t wire = l->items[pin->item].kind == CP_ITEM_UNIT
            ? wire_at(c, pin->x, pin->y) : l->wire_count;
        if (wire < l->wire_count && !c->named[piece_of(c, wire)]) {
            return refuse(c, "layout_name", net_name(c, pin->net),
                "A wire at a pin has no label with the name of its net.");
        }
    }
    return true;
}

bool cp_layout_places(const CpSchematic *design, size_t sheet,
                      const CpLayout *layout, CpSchemError *error)
{
    if (design == NULL || layout == NULL || error == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    Checker *c = &checker_state;
    c->design = design;
    c->layout = layout;
    c->error = error;
    c->sheet = sheet;
    c->area_count = 0U;
    c->contact_count = 0U;
    return (bool)(collect(c) && collect_contacts(c) && check_page(c)
                  && check_areas(c) && check_wire_areas(c) && check_points(c)
                  && check_wires(c) && check_nodes(c));
}

bool cp_layout_check(const CpSchematic *design, size_t sheet,
                     const CpLayout *layout, CpSchemError *error)
{
    return (bool)(cp_layout_places(design, sheet, layout, error)
                  && check_names(&checker_state));
}

/* Free space */

/* The wire is not on the body or on its edge. The wire of a pin can start at
 * the edge. */
static bool wire_clear(const CpLayoutWire *w, size_t item,
                       const CpSchemBox *body)
{
    const CpSchemBox box = wire_box(w);
    return (bool)((w->owner.item == item && w->owner.part == 0U)
                  || !wires_meet(&box, body));
}

/* The space around the body is one grid step or more. */
static bool body_clear(const CpSchematic *design, const CpLayout *layout,
                       size_t item)
{
    const CpSchemBox body = cp_layout_body_box(design, &layout->items[item]);
    const CpSchemBox around = {body.left - CP_LAYOUT_GRID,
        body.top - CP_LAYOUT_GRID, body.right + CP_LAYOUT_GRID,
        body.bottom + CP_LAYOUT_GRID};
    if (layout->items[item].kind == CP_ITEM_PORT || body.left > body.right) {
        return true;
    }
    for (size_t i = 0U; i < item; ++i) {
        const CpSchemBox other = cp_layout_body_box(design, &layout->items[i]);
        if (layout->items[i].kind != CP_ITEM_PORT && other.left <= other.right
            && overlap(&around, &other)) {
            return false;
        }
    }
    size_t i = 0U;
    while (i < layout->wire_count
           && wire_clear(&layout->wires[i], item, &body)) {
        i++;
    }
    return (bool)(i == layout->wire_count);
}

bool cp_layout_clear(const CpSchematic *design, const CpLayout *layout,
                     size_t from)
{
    if (design == NULL || layout == NULL) {
        return false;
    }
    size_t i = from;
    while (i < layout->item_count && body_clear(design, layout, i)) {
        i++;
    }
    return (bool)(i >= layout->item_count);
}

bool cp_layout_obstacles(const CpSchematic *design, size_t sheet,
                         const CpLayout *layout, CpLayoutObstacles *out)
{
    CpSchemError error;
    if (design == NULL || layout == NULL || out == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    Checker *c = &checker_state;
    cp_zero_bytes(&error, sizeof error);
    c->design = design;
    c->layout = layout;
    c->error = &error;
    c->sheet = sheet;
    c->area_count = 0U;
    c->contact_count = 0U;
    const bool good = (bool)(collect(c) && collect_contacts(c));
    c->error = NULL;
    out->area_count = c->area_count;
    out->labels = c->area_count - layout->text_count - layout->label_count;
    out->pin_count = c->contact_count;
    for (size_t i = 0U; i < c->area_count; ++i) {
        out->areas[i] = c->areas[i].box;
        out->bodies[i] = (bool)(c->areas[i].kind == AREA_BODY);
    }
    for (size_t i = 0U; i < c->contact_count; ++i) {
        const CpLayoutPoint pin = {{c->contacts[i].item, 0U, 0U},
            c->contacts[i].x, c->contacts[i].y};
        out->pins[i] = pin;
    }
    return good;
}
