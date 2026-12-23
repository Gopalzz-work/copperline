#include "schem_write.h"
#include "schem_symbol.h"
#include "text.h"

enum { MAX_SORT = CP_LAYOUT_MAX_WIRES, FIELD_STEP = 1905000 };

typedef struct {
    char uuid[CP_UUID_CAP];
    size_t index;
} Keyed;

typedef struct {
    const CpSchematic *design;
    const CpSchemSheet *sheet;
    const CpLayout *layout;
    CpText *out;
    CpSchemError *error;
    Keyed keys[MAX_SORT];
} Writer;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Writer writer_state;

static void add(const Writer *w, const char *text)
{
    cp_text_add(w->out, text);
}

static void string(const Writer *w, const char *text)
{
    cp_symbol_put_string(w->out, text);
}

static void number(const Writer *w, unsigned long long value)
{
    cp_text_uint(w->out, value);
}

static void at(const Writer *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_symbol_put_length(w->out, x);
    cp_text_char(w->out, ' ');
    cp_symbol_put_length(w->out, y);
}

static void uuid_line(const Writer *w, const char *indent, const char *uuid) // NOLINT(bugprone-easily-swappable-parameters)
{
    add(w, indent);
    add(w, "(uuid ");
    string(w, uuid);
    add(w, ")");
}

/* Identifiers */

/* The number of a symbol pin and its position among pins with that number. */
static bool pin_key(const CpSchematic *d, const CpSchemPart *part, size_t index,
                    char out[CP_NAME_CAP])
{
    const CpSchemSymbolPin *pins = &d->symbol_pins[part->symbol_pin_start];
    unsigned long long same = 0ULL;
    for (size_t i = 0U; i < index; ++i) {
        same += cp_text_is(pins[i].number, pins[index].number) ? 1ULL : 0ULL;
    }
    CpText text;
    cp_text_init(&text, out, CP_NAME_CAP);
    cp_text_add(&text, pins[index].number);
    cp_text_char(&text, '/');
    cp_text_uint(&text, same);
    return (bool)!text.failed;
}

/* An element of one placed unit. component is a component of the first instance
 * of the sheet. */
static bool unit_uuid(const CpSchematic *d, const char *kind,
                      size_t component, unsigned unit, // NOLINT(bugprone-easily-swappable-parameters)
                      const CpLayoutOwner *owner, char out[CP_UUID_CAP])
{
    const CpSchemPart *part = &d->parts[d->components[component].part];
    char group[24];
    char pin[CP_NAME_CAP] = {0};
    CpText text;
    cp_text_init(&text, group, sizeof group);
    cp_text_add(&text, "unit/");
    cp_text_uint(&text, (unsigned long long)unit);
    cp_text_char(&text, '/');
    cp_text_uint(&text, (unsigned long long)owner->part);
    if (text.failed || (part->symbol_pin_count > 0U
                        && !pin_key(d, part, owner->pin, pin))) {
        return false;
    }
    const CpCircuitComponent *source = &d->graph.components[component];
    const char *const identity[] = {source->instance_path, group,
                                    source->source_component_id, pin};
    return cp_schem_uuid(d, kind, identity, 4U, out);
}

bool cp_write_unit_uuid(const CpSchematic *design, size_t component,
                        unsigned unit, char out[CP_UUID_CAP])
{
    const CpLayoutOwner owner = {0U, 0U, 0U};
    return unit_uuid(design, "symbol", component, unit, &owner, out);
}

/* The stable name of the element: the sheet, the object that owns it and the
 * pin of the object. No position is in it. */
static bool element_uuid(const Writer *w, const char *kind,
                         const CpLayoutOwner *owner, char out[CP_UUID_CAP])
{
    const CpSchematic *d = w->design;
    const CpLayoutItem *item = &w->layout->items[owner->item];
    char group[24];
    char pin[CP_NAME_CAP] = {0};
    const char *name = NULL;
    CpText text;
    cp_text_init(&text, group, sizeof group);
    if (item->kind == CP_ITEM_UNIT) {
        return unit_uuid(d, kind, item->index, item->unit, owner, out);
    }
    if (item->kind == CP_ITEM_SHEET) {
        size_t port = 0U;
        cp_text_add(&text, "sheet");
        name = cp_schem_instance_name(d, &d->instances[item->index]);
        if (cp_layout_sheet_pin(d, item->index, owner->pin, &port) >= 0) {
            (void)cp_copy(pin, sizeof pin, d->nets[port].name);
        }
    } else {
        cp_text_add(&text, item->kind == CP_ITEM_FLAG ? "flag" : "port");
        name = d->nets[item->index].name;
    }
    cp_text_char(&text, '/');
    cp_text_uint(&text, (unsigned long long)owner->part);
    const char *const identity[] = {d->instances[w->sheet->first].path, group,
                                    name, pin};
    return (bool)(!text.failed && cp_schem_uuid(d, kind, identity, 4U, out));
}

static void sift_key(Keyed *keys, size_t index, size_t gap) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Keyed item = keys[index];
    size_t k = index;
    while (k >= gap && cp_string_compare(keys[k - gap].uuid, item.uuid) > 0) {
        keys[k] = keys[k - gap];
        k -= gap;
    }
    keys[k] = item;
}

static void sort_keys(Keyed *keys, size_t count)
{
    for (size_t gap = count / 2U; gap > 0U; gap /= 2U) {
        for (size_t i = gap; i < count; ++i) {
            sift_key(keys, i, gap);
        }
    }
}

bool cp_write_instance_path(const CpSchematic *design, size_t instance,
                            char out[CP_INSTANCE_CAP])
{
    int chain[CP_CIRCUIT_MAX_HIERARCHY + 1];
    size_t depth = 0U;
    int step = (int)instance;
    while (step >= 0 && depth < sizeof chain / sizeof chain[0]) {
        chain[depth] = step;
        depth++;
        step = design->instances[step].parent;
    }
    CpText text;
    cp_text_init(&text, out, CP_INSTANCE_CAP);
    for (size_t i = depth; i > 0U; --i) {
        cp_text_char(&text, '/');
        cp_text_add(&text, design->instances[chain[i - 1U]].uuid);
    }
    return (bool)(!text.failed && step < 0);
}

unsigned cp_write_flag_number(const CpSchematic *design, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                              size_t net)
{
    const CpSchemSheet *sheet =
        &design->sheets[design->instances[instance].sheet];
    return (unsigned)((instance + 1U) * 1000U + (net - sheet->net_start) + 1U);
}

/* Elements without text */

static bool put_junctions(Writer *w)
{
    const CpLayout *l = w->layout;
    for (size_t i = 0U; i < l->junction_count; ++i) {
        w->keys[i].index = i;
        if (!element_uuid(w, "junction", &l->junctions[i].owner,
                          w->keys[i].uuid)) {
            return false;
        }
    }
    sort_keys(w->keys, l->junction_count);
    for (size_t i = 0U; i < l->junction_count; ++i) {
        const CpLayoutPoint *p = &l->junctions[w->keys[i].index];
        add(w, "\n\t(junction\n\t\t(at ");
        at(w, p->x, p->y);
        add(w, ")\n\t\t(diameter 0)\n\t\t(color 0 0 0 0)");
        uuid_line(w, "\n\t\t", w->keys[i].uuid);
        add(w, "\n\t)");
    }
    return true;
}

static bool put_no_connects(Writer *w)
{
    const CpLayout *l = w->layout;
    for (size_t i = 0U; i < l->no_connect_count; ++i) {
        w->keys[i].index = i;
        if (!element_uuid(w, "no_connect", &l->no_connects[i].owner,
                          w->keys[i].uuid)) {
            return false;
        }
    }
    sort_keys(w->keys, l->no_connect_count);
    for (size_t i = 0U; i < l->no_connect_count; ++i) {
        const CpLayoutPoint *p = &l->no_connects[w->keys[i].index];
        add(w, "\n\t(no_connect\n\t\t(at ");
        at(w, p->x, p->y);
        add(w, ")");
        uuid_line(w, "\n\t\t", w->keys[i].uuid);
        add(w, "\n\t)");
    }
    return true;
}

static bool put_wires(Writer *w)
{
    const CpLayout *l = w->layout;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        w->keys[i].index = i;
        if (!element_uuid(w, "wire", &l->wires[i].owner, w->keys[i].uuid)) {
            return false;
        }
    }
    sort_keys(w->keys, l->wire_count);
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpLayoutWire *p = &l->wires[w->keys[i].index];
        add(w, "\n\t(wire\n\t\t(pts\n\t\t\t(xy ");
        at(w, p->x1, p->y1);
        add(w, ") (xy ");
        at(w, p->x2, p->y2);
        add(w, ")\n\t\t)\n\t\t(stroke\n\t\t\t(width 0)\n\t\t\t(type default)\n\t\t)");
        uuid_line(w, "\n\t\t", w->keys[i].uuid);
        add(w, "\n\t)");
    }
    return true;
}

/* Labels */

static void put_effects(const Writer *w, unsigned angle, bool port)
{
    bool right = (bool)(angle >= 180U);
    add(w, "\n\t\t(effects\n\t\t\t(font\n\t\t\t\t(size 1.27 1.27)\n\t\t\t)");
    add(w, right ? "\n\t\t\t(justify right" : "\n\t\t\t(justify left");
    add(w, port ? ")\n\t\t)" : " bottom)\n\t\t)");
}

static bool put_labels(Writer *w, bool port)
{
    const CpLayout *l = w->layout;
    size_t count = 0U;
    for (size_t i = 0U; i < l->label_count; ++i) {
        if (l->labels[i].port != port) {
            continue;
        }
        w->keys[count].index = i;
        if (!element_uuid(w, "label", &l->labels[i].owner,
                          w->keys[count].uuid)) {
            return false;
        }
        count++;
    }
    sort_keys(w->keys, count);
    for (size_t i = 0U; i < count; ++i) {
        const CpLayoutLabel *p = &l->labels[w->keys[i].index];
        add(w, port ? "\n\t(hierarchical_label " : "\n\t(label ");
        cp_schem_put_net_name(w->out, w->design->nets[p->net].name);
        add(w, port ? "\n\t\t(shape passive)\n\t\t(at " : "\n\t\t(at ");
        at(w, p->x, p->y);
        cp_text_char(w->out, ' ');
        number(w, (unsigned long long)p->angle);
        add(w, ")");
        put_effects(w, p->angle, port);
        uuid_line(w, "\n\t\t", w->keys[i].uuid);
        add(w, "\n\t)");
    }
    return true;
}

/* Texts */

static bool text_uuid(const Writer *w, const CpLayoutText *text,
                      char out[CP_UUID_CAP])
{
    static const char *const roles[] = {"title", "path", "heading", "block",
                                        "index", "note"};
    const CpSchematic *d = w->design;
    const char *const identity[] = {d->instances[w->sheet->first].path,
                                    roles[text->role], text->key};
    return cp_schem_uuid(d, "text", identity, 3U, out);
}

static bool put_texts(Writer *w)
{
    const CpLayout *l = w->layout;
    for (size_t i = 0U; i < l->text_count; ++i) {
        w->keys[i].index = i;
        if (!text_uuid(w, &l->texts[i], w->keys[i].uuid)) {
            return false;
        }
    }
    sort_keys(w->keys, l->text_count);
    for (size_t i = 0U; i < l->text_count; ++i) {
        const CpLayoutText *p = &l->texts[w->keys[i].index];
        add(w, "\n\t(text ");
        string(w, p->text);
        add(w, "\n\t\t(exclude_from_sim no)\n\t\t(at ");
        at(w, p->x, p->y);
        add(w, " 0)\n\t\t(effects\n\t\t\t(font\n\t\t\t\t(size ");
        at(w, p->size, p->size);
        add(w, p->bold ? ")\n\t\t\t\t(bold yes)\n\t\t\t)" : ")\n\t\t\t)");
        add(w, "\n\t\t\t(justify left top)\n\t\t)");
        uuid_line(w, "\n\t\t", w->keys[i].uuid);
        add(w, "\n\t)");
    }
    return true;
}

/* Symbols */

typedef struct {
    const char *name;
    const char *value;
    int64_t x;
    int64_t y;
    bool hidden;
} Field;

static void put_field(const Writer *w, const Field *field)
{
    add(w, "\n\t\t(property ");
    string(w, field->name);
    cp_text_char(w->out, ' ');
    string(w, field->value);
    add(w, "\n\t\t\t(at ");
    at(w, field->x, field->y);
    add(w, " 0)");
    if (field->hidden) {
        add(w, "\n\t\t\t(hide yes)");
    }
    add(w, "\n\t\t\t(show_name no)\n\t\t\t(do_not_autoplace no)\n\t\t\t(effects\n\t\t\t\t(font\n\t\t\t\t\t(size 1.27 1.27)\n\t\t\t\t)");
    if (!field->hidden) {
        add(w, "\n\t\t\t\t(justify left)");
    }
    add(w, "\n\t\t\t)\n\t\t)");
}

static void put_fields(const Writer *w, const CpLayoutItem *item,
                       const CpSchemPart *part, const char *reference, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *value)
{
    bool flag = (bool)(item->kind == CP_ITEM_FLAG);
    bool link = (bool)(part->source_locator[0] == 'h'
                       && part->source_locator[1] == 't'
                       && part->source_locator[2] == 't'
                       && part->source_locator[3] == 'p');
    const Field fields[] = {
        {"Reference", reference, item->text_x, item->text_y, flag},
        {"Value", value, item->text_x, item->text_y + FIELD_STEP, false},
        {"Footprint", part->footprint, item->x, item->y, true},
        {"Datasheet", link ? part->source_locator : "", item->x, item->y, true},
        {"Description", "", item->x, item->y, true},
        {"Manufacturer", part->manufacturer, item->x, item->y, true},
        {"MPN", part->orderable_id, item->x, item->y, true}};
    size_t count = sizeof fields / sizeof fields[0];
    count = flag ? count - 2U : count;
    for (size_t i = 0U; i < count; ++i) {
        put_field(w, &fields[i]);
    }
}

static const char *identity_of(const Writer *w, const CpSchemPart *part,
                               const CpSchemSymbolPin *pin)
{
    return &w->design->definitions[part->embedded.start + pin->identity_start];
}

static bool same_identity(const Writer *w, const CpSchemPart *part,
                          const CpSchemSymbolPin *a, const CpSchemSymbolPin *b)
{
    const char *left = identity_of(w, part, a);
    const char *right = identity_of(w, part, b);
    size_t i = 0U;
    while (i < a->identity_length && i < b->identity_length
           && left[i] == right[i]) {
        i++;
    }
    return (bool)(i == a->identity_length && i == b->identity_length);
}

/* Each pin of the definition has one identifier. Its number is the text of the
 * definition, so that KiCad finds it: pins with the notation [3,9] are one
 * pin. KiCad writes the pins of all units for each unit. */
static bool put_pins(const Writer *w, const CpLayoutOwner *owner,
                     const CpSchemPart *part)
{
    const CpSchemSymbolPin *pins =
        &w->design->symbol_pins[part->symbol_pin_start];
    for (size_t i = 0U; i < part->symbol_pin_count; ++i) {
        bool own = true;
        for (size_t k = 0U; k < i && own; ++k) {
            own = (bool)!same_identity(w, part, &pins[k], &pins[i]);
        }
        if (!own) {
            continue;
        }
        CpLayoutOwner pin = *owner;
        pin.pin = i;
        char uuid[CP_UUID_CAP];
        if (!element_uuid(w, "pin", &pin, uuid)) {
            return false;
        }
        add(w, "\n\t\t(pin \"");
        const char *identity = identity_of(w, part, &pins[i]);
        for (size_t k = 0U; k < pins[i].identity_length; ++k) {
            cp_text_char(w->out, identity[k]);
        }
        cp_text_char(w->out, '"');
        uuid_line(w, "\n\t\t\t", uuid);
        add(w, "\n\t\t)");
    }
    return true;
}

static bool instance_reference(const Writer *w, const CpLayoutItem *item,
                               size_t instance, char out[CP_NAME_CAP])
{
    const CpSchematic *d = w->design;
    if (item->kind == CP_ITEM_FLAG) {
        CpText text;
        cp_text_init(&text, out, CP_NAME_CAP);
        cp_text_add(&text, "#FLG");
        cp_text_uint(&text, (unsigned long long)cp_write_flag_number(d,
            instance, item->index));
        return (bool)!text.failed;
    }
    int same = cp_schem_counterpart(d, d->instances[instance].path,
        d->graph.components[item->index].display_reference);
    return (bool)(same >= 0
                  && cp_copy(out, CP_NAME_CAP, d->components[same].reference));
}

/* The next path after last, in byte order, of a parent or an instance of this
 * sheet. KiCad writes the instances in this order. */
static size_t next_path(const Writer *w, const char *last,
                        char path[CP_INSTANCE_CAP])
{
    const CpSchematic *d = w->design;
    size_t best = d->instance_count;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        char own[CP_INSTANCE_CAP];
        if (&d->sheets[d->instances[i].sheet] == w->sheet
            && cp_write_instance_path(d, i, own)
            && cp_string_compare(own, last) > 0
            && (best == d->instance_count
                || cp_string_compare(own, path) < 0)) {
            best = i;
            (void)cp_copy(path, CP_INSTANCE_CAP, own);
        }
    }
    return best;
}

static bool put_instances(const Writer *w, const CpLayoutItem *item)
{
    const CpSchematic *d = w->design;
    add(w, "\n\t\t(instances\n\t\t\t(project ");
    string(w, d->project);
    char last[CP_INSTANCE_CAP] = {0};
    for (size_t step = 0U; step < w->sheet->instance_count; ++step) {
        char path[CP_INSTANCE_CAP] = {0};
        char reference[CP_NAME_CAP];
        size_t i = next_path(w, last, path);
        if (i >= d->instance_count
            || !instance_reference(w, item, i, reference)) {
            return false;
        }
        (void)cp_copy(last, sizeof last, path);
        add(w, "\n\t\t\t\t(path ");
        string(w, path);
        add(w, "\n\t\t\t\t\t(reference ");
        string(w, reference);
        add(w, ")\n\t\t\t\t\t(unit ");
        number(w, (unsigned long long)item->unit);
        add(w, ")\n\t\t\t\t)");
    }
    add(w, "\n\t\t\t)\n\t\t)");
    return true;
}

static void put_use(const Writer *w, const CpKlibUse *use, bool fitted)
{
    const bool values[] = {use->exclude_from_sim, use->in_bom, use->on_board,
                           use->in_pos_files, !fitted};
    static const char *const names[] = {"exclude_from_sim", "in_bom",
        "on_board", "in_pos_files", "dnp"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        add(w, "\n\t\t(");
        add(w, names[i]);
        add(w, values[i] ? " yes)" : " no)");
    }
}

static bool put_symbol(const Writer *w, const Keyed *key)
{
    const CpSchematic *d = w->design;
    const CpLayoutItem *item = &w->layout->items[key->index];
    bool flag = (bool)(item->kind == CP_ITEM_FLAG);
    const CpSchemPart *part = &d->parts[flag ? d->part_count
        : d->components[item->index].part];
    char reference[CP_NAME_CAP];
    if (!instance_reference(w, item, w->sheet->first, reference)) {
        return false;
    }
    bool fitted = (bool)(flag || d->components[item->index].fitted);
    add(w, "\n\t(symbol\n\t\t(lib_id ");
    string(w, part->library_id);
    add(w, ")\n\t\t(at ");
    at(w, item->x, item->y);
    add(w, " 0)\n\t\t(unit ");
    number(w, (unsigned long long)item->unit);
    add(w, ")\n\t\t(body_style 1)");
    put_use(w, &part->use, fitted);
    uuid_line(w, "\n\t\t", key->uuid);
    put_fields(w, item, part, reference,
               flag ? "PWR_FLAG" : d->components[item->index].value);
    const CpLayoutOwner owner = {key->index, 0U, 0U};
    if (!put_pins(w, &owner, part) || !put_instances(w, item)) {
        return false;
    }
    add(w, "\n\t)");
    return true;
}

static bool put_symbols(Writer *w)
{
    size_t count = 0U;
    for (size_t i = 0U; i < w->layout->item_count; ++i) {
        const CpLayoutItem *item = &w->layout->items[i];
        if (item->kind != CP_ITEM_UNIT && item->kind != CP_ITEM_FLAG) {
            continue;
        }
        const CpLayoutOwner owner = {i, 0U, 0U};
        w->keys[count].index = i;
        if (!element_uuid(w, "symbol", &owner, w->keys[count].uuid)) {
            return false;
        }
        count++;
    }
    sort_keys(w->keys, count);
    for (size_t i = 0U; i < count; ++i) {
        if (!put_symbol(w, &w->keys[i])) {
            return false;
        }
    }
    return true;
}

/* Child sheets */

/* The place of this pin, or NULL when the layout does not give it. */
static const CpLayoutSheetPin *pin_place(const CpLayout *l, size_t item, // NOLINT(bugprone-easily-swappable-parameters)
                                         size_t pin)
{
    for (size_t i = 0U; i < l->sheet_pin_count; ++i) {
        if (l->sheet_pins[i].item == item && l->sheet_pins[i].pin == pin) {
            return &l->sheet_pins[i];
        }
    }
    return NULL;
}

static bool put_sheet_pins(const Writer *w, size_t index)
{
    const CpSchematic *d = w->design;
    const CpLayoutItem *item = &w->layout->items[index];
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_NETS; ++i) {
        size_t port = 0U;
        char uuid[CP_UUID_CAP];
        const CpLayoutOwner owner = {index, i, 0U};
        if (cp_layout_sheet_pin(d, item->index, i, &port) < 0) {
            return true;
        }
        const CpLayoutSheetPin *place = pin_place(w->layout, index, i);
        if (place == NULL || !element_uuid(w, "sheet_pin", &owner, uuid)) {
            return false;
        }
        bool left = (bool)(place->angle == 180U);
        add(w, "\n\t\t(pin ");
        cp_schem_put_net_name(w->out, d->nets[port].name);
        add(w, " passive\n\t\t\t(at ");
        at(w, place->x, place->y);
        add(w, left ? " 180)" : " 0)");
        uuid_line(w, "\n\t\t\t", uuid);
        add(w, "\n\t\t\t(effects\n\t\t\t\t(font\n\t\t\t\t\t(size 1.27 1.27)\n\t\t\t\t)\n\t\t\t\t(justify ");
        add(w, left ? "left)" : "right)");
        add(w, "\n\t\t\t)\n\t\t)");
    }
    return true;
}

static void put_sheet_field(const Writer *w, const Field *field, bool below)
{
    add(w, "\n\t\t(property ");
    string(w, field->name);
    cp_text_char(w->out, ' ');
    string(w, field->value);
    add(w, "\n\t\t\t(at ");
    at(w, field->x, field->y);
    add(w, " 0)\n\t\t\t(show_name no)\n\t\t\t(do_not_autoplace no)\n\t\t\t(effects\n\t\t\t\t(font\n\t\t\t\t\t(size 1.27 1.27)\n\t\t\t\t)\n\t\t\t\t(justify left ");
    add(w, below ? "top" : "bottom");
    add(w, ")\n\t\t\t)\n\t\t)");
}

static size_t find_child(const CpSchematic *d, size_t parent, const char *name)
{
    size_t i = 0U;
    while (i < d->instance_count
           && (d->instances[i].parent != (int)parent
               || !cp_text_is(cp_schem_instance_name(d, &d->instances[i]),
                              name))) {
        i++;
    }
    return i;
}

/* The child sheet in each instance of this sheet. */
static bool put_pages(const Writer *w, size_t child)
{
    const CpSchematic *d = w->design;
    const char *name = cp_schem_instance_name(d, &d->instances[child]);
    char last[CP_INSTANCE_CAP] = {0};
    add(w, "\n\t\t(instances\n\t\t\t(project ");
    string(w, d->project);
    for (size_t step = 0U; step < w->sheet->instance_count; ++step) {
        char path[CP_INSTANCE_CAP] = {0};
        size_t parent = next_path(w, last, path);
        size_t page = parent >= d->instance_count
            ? d->instance_count : find_child(d, parent, name);
        if (page >= d->instance_count) {
            return false;
        }
        (void)cp_copy(last, sizeof last, path);
        add(w, "\n\t\t\t\t(path ");
        string(w, path);
        add(w, "\n\t\t\t\t\t(page \"");
        number(w, (unsigned long long)page + 1ULL);
        add(w, "\")\n\t\t\t\t)");
    }
    add(w, "\n\t\t\t)\n\t\t)");
    return true;
}

static bool put_child(const Writer *w, const Keyed *key)
{
    const CpSchematic *d = w->design;
    const CpLayoutItem *item = &w->layout->items[key->index];
    const CpSchemInstance *child = &d->instances[item->index];
    add(w, "\n\t(sheet\n\t\t(at ");
    at(w, item->x, item->y);
    add(w, ")\n\t\t(size ");
    at(w, item->width, item->height);
    add(w, ")\n\t\t(exclude_from_sim no)\n\t\t(in_bom yes)\n\t\t(on_board yes)\n\t\t(dnp no)\n\t\t(stroke\n\t\t\t(width 0.1524)\n\t\t\t(type solid)\n\t\t)\n\t\t(fill\n\t\t\t(color 0 0 0 0)\n\t\t)");
    uuid_line(w, "\n\t\t", key->uuid);
    const Field name = {"Sheetname", cp_schem_instance_name(d, child), item->x,
        item->y - FIELD_STEP / 3, false};
    const Field file = {"Sheetfile", d->sheets[child->sheet].file, item->x,
        item->y + item->height + FIELD_STEP / 3, false};
    put_sheet_field(w, &name, false);
    put_sheet_field(w, &file, true);
    if (!put_sheet_pins(w, key->index) || !put_pages(w, item->index)) {
        return false;
    }
    add(w, "\n\t)");
    return true;
}

static bool put_children(Writer *w)
{
    size_t count = 0U;
    for (size_t i = 0U; i < w->layout->item_count; ++i) {
        const CpLayoutItem *item = &w->layout->items[i];
        if (item->kind == CP_ITEM_SHEET) {
            w->keys[count].index = i;
            (void)cp_copy(w->keys[count].uuid, sizeof w->keys[count].uuid,
                          w->design->instances[item->index].uuid);
            count++;
        }
    }
    sort_keys(w->keys, count);
    for (size_t i = 0U; i < count; ++i) {
        if (!put_child(w, &w->keys[i])) {
            return false;
        }
    }
    return true;
}

/* Definitions in the order of their identifiers */

static bool part_used(const Writer *w, size_t part)
{
    const CpSchematic *d = w->design;
    for (size_t i = 0U; i < w->layout->item_count; ++i) {
        const CpLayoutItem *item = &w->layout->items[i];
        if ((item->kind == CP_ITEM_FLAG && part == d->part_count)
            || (item->kind == CP_ITEM_UNIT
                && d->components[item->index].part == part)) {
            return true;
        }
    }
    return false;
}

/* The used part with the first library identifier after the last one. */
static const CpSchemPart *next_definition(const Writer *w, const char *last)
{
    const CpSchematic *d = w->design;
    const CpSchemPart *next = NULL;
    for (size_t i = 0U; i <= d->part_count; ++i) {
        const CpSchemPart *part = &d->parts[i];
        if (part_used(w, i) && cp_string_compare(part->library_id, last) > 0
            && (next == NULL || cp_string_compare(part->library_id,
                                                  next->library_id) < 0)) {
            next = part;
        }
    }
    return next;
}

static void put_definitions(const Writer *w)
{
    const CpSchematic *d = w->design;
    const char *last = "";
    add(w, "\n\t(lib_symbols");
    for (size_t step = 0U; step <= d->part_count; ++step) {
        const CpSchemPart *next = next_definition(w, last);
        if (next == NULL) {
            break;
        }
        add(w, "\n\t\t");
        add(w, &d->definitions[next->embedded.start]);
        last = next->library_id;
    }
    add(w, last[0] == '\0' ? ")" : "\n\t)");
}

bool cp_write_sheet(const CpSchematic *design, size_t sheet,
                    const CpLayout *layout, CpText *out, CpSchemError *error)
{
    if (design == NULL || layout == NULL || out == NULL || error == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    Writer *w = &writer_state;
    w->design = design;
    w->sheet = &design->sheets[sheet];
    w->layout = layout;
    w->out = out;
    w->error = error;
    char uuid[CP_UUID_CAP];
    const char *const identity[] = {design->instances[w->sheet->first].path};
    bool root = (bool)(design->instances[w->sheet->first].parent < 0);
    if (!cp_schem_uuid(design, root ? "root" : "file", identity, 1U, uuid)) {
        return cp_schem_limit(error, w->sheet->file);
    }
    add(w, "(kicad_sch\n\t(version ");
    number(w, (unsigned long long)cp_adapter_schematic_format());
    add(w, ")\n\t(generator \"copperline\")\n\t(generator_version \"10.0\")");
    uuid_line(w, "\n\t", uuid);
    add(w, "\n\t(paper ");
    string(w, layout->paper);
    add(w, ")\n\t(title_block\n\t\t(title ");
    string(w, w->sheet->title);
    if (design->revision[0] != '\0') {
        add(w, ")\n\t\t(rev ");
        string(w, design->revision);
    }
    add(w, ")\n\t)");
    put_definitions(w);
    bool complete = (bool)(put_texts(w) && put_junctions(w) && put_no_connects(w)
        && put_wires(w) && put_labels(w, false) && put_labels(w, true)
        && put_symbols(w) && put_children(w));
    if (root) {
        add(w, "\n\t(sheet_instances\n\t\t(path \"/\"\n\t\t\t(page \"1\")\n\t\t)\n\t)");
    }
    add(w, "\n)\n");
    return (bool)((complete && !out->failed)
                  || cp_schem_limit(error, w->sheet->file));
}

/* Other files */

bool cp_write_project(const CpSchematic *design, CpText *out)
{
    cp_text_add(out, "{\n  \"board\": {},\n  \"boards\": [],\n  \"meta\": {\n    \"filename\": \"");
    cp_text_add(out, design->project);
    cp_text_add(out, ".kicad_pro\",\n    \"version\": 3\n  },\n  \"schematic\": {},\n  \"sheets\": [],\n  \"text_variables\": {}\n}\n");
    return (bool)!out->failed;
}

bool cp_write_table(CpText *out)
{
    cp_text_add(out, "(sym_lib_table\n\t(version ");
    cp_text_uint(out, (unsigned long long)cp_adapter_table_format());
    cp_text_add(out, ")\n\t(lib (name \"");
    cp_text_add(out, cp_symbol_local_nickname());
    cp_text_add(out, "\") (type \"KiCad\") (uri \"${KIPRJMOD}/");
    cp_text_add(out, cp_symbol_local_file());
    cp_text_add(out, "\") (options \"\") (descr \"Symbols that Copperline generated for this project\"))\n)\n");
    return (bool)!out->failed;
}

bool cp_write_toolchain(const CpCandidate *toolchain, CpText *out)
{
    if (toolchain == NULL) {
        return false;
    }
    cp_text_add(out, "{\n  \"schema\": \"copperline.toolchain.v1\",\n  \"adapter\": \"kicad\",\n  \"profile_id\": \"");
    cp_text_add(out, cp_adapter_profile_id());
    cp_text_add(out, "\",\n  \"build\": {\n    \"version\": \"");
    cp_text_add(out, toolchain->version);
    cp_text_add(out, "\",\n    \"commit\": \"");
    cp_text_add(out, toolchain->commit);
    cp_text_add(out, "\"\n  },\n  \"libraries\": {\n    \"symbols\": {\n      \"fingerprint\": \"");
    cp_text_add(out, toolchain->symbols.fingerprint);
    cp_text_add(out, "\"\n    },\n    \"footprints\": {\n      \"fingerprint\": \"");
    cp_text_add(out, toolchain->footprints.fingerprint);
    cp_text_add(out, "\"\n    }\n  }\n}\n");
    return (bool)!out->failed;
}
