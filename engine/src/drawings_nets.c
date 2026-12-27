#include "drawings.h"
#include "text.h"

/* The pins as KiCad connects them, and where each pin is on the sheets. */

/* The length of the next character, with {slash} as one. KiCad writes it for a
 * slash in the name of a label, and the netlist has the slash. */
static size_t name_step(const char *text, char *out)
{
    static const char token[] = "{slash}";
    size_t i = 0U;
    while (token[i] != '\0' && text[i] == token[i]) {
        i++;
    }
    *out = (char)(token[i] == '\0' ? '/' : text[0]);
    return token[i] == '\0' ? i : (size_t)(text[0] == '\0' ? 0U : 1U);
}

bool cp_drawings_same_name(const char *left, const char *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    char a = ' ';
    char b = ' ';
    size_t i = 0U;
    size_t k = 0U;
    while (a == b && a != '\0') {
        i += name_step(&left[i], &a);
        k += name_step(&right[k], &b);
    }
    return (bool)(a == b);
}

bool cp_drawings_net_is(const char *name, const char *stated) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool found = cp_drawings_same_name(name, stated);
    for (size_t i = 0U; name[i] != '\0' && !found; ++i) {
        found = (bool)(name[i] == '/'
                       && cp_drawings_same_name(&name[i + 1U], stated));
    }
    return found;
}

static bool same_spot(const CpRvSpot *a, const CpRvSpot *b)
{
    if (!a->placed || !b->placed) {
        return (bool)(a->placed == b->placed);
    }
    return (bool)(a->instance == b->instance && a->x == b->x && a->y == b->y);
}

/* One point of a symbol can have several pins. KiCad gives them one net also
 * when nothing else is there. */
bool cp_drawings_net_alone(const CpDrawings *drawings, size_t net)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    const size_t start = drawings->net_start[net];
    for (size_t k = start + 1U; k < drawings->net_start[net + 1U]; ++k) {
        const size_t first = drawings->net_pins[start];
        const size_t pin = drawings->net_pins[k];
        if (s->pins[pin].component != s->pins[first].component
            || !same_spot(&drawings->spots[pin], &drawings->spots[first])) {
            return false;
        }
    }
    return true;
}

bool cp_drawings_pin_open(const CpDrawings *drawings, size_t pin)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    const size_t net = s->pins[pin].net;
    if (!cp_drawings_net_alone(drawings, net)) {
        return false;
    }
    /* A mark is for all pins at its point. */
    for (size_t k = drawings->net_start[net]; k < drawings->net_start[net + 1U];
         ++k) {
        const CpSnapPin *p = &s->pins[drawings->net_pins[k]];
        if (p->no_connect
            || cp_text_is(cp_snap_text(s, p->type), "no_connect")) {
            return false;
        }
    }
    return true;
}

const char *cp_drawings_net_label(const CpDrawings *drawings, size_t net)
{
    static const char *const made[] = {"unconnected-(", "Net-("};
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    const char *name = cp_snap_text(s, s->nets[net].name);
    for (size_t i = 0U; i < sizeof made / sizeof made[0]; ++i) {
        size_t k = 0U;
        while (made[i][k] != '\0' && name[k] == made[i][k]) {
            k++;
        }
        if (made[i][k] == '\0') {
            return "";
        }
    }
    return name;
}

void cp_drawings_function(const CpDrawings *drawings, size_t pin,
                          char out[CP_NAME_CAP])
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    const char *function = cp_snap_text(s, s->pins[pin].function);
    const char *number = cp_snap_text(s, s->pins[pin].number);
    size_t length = 0U;
    size_t digits = 0U;
    CpText text;
    while (function[length] != '\0') {
        length++;
    }
    while (number[digits] != '\0') {
        digits++;
    }
    if (length > digits && function[length - digits - 1U] == '_'
        && cp_text_is(&function[length - digits], number)) {
        length -= digits + 1U;
    }
    cp_text_init(&text, out, CP_NAME_CAP);
    for (size_t i = 0U; i < length; ++i) {
        cp_text_char(&text, function[i]);
    }
}

/* Orders */

static int order_components(const void *context, size_t left, size_t right)
{
    const CpSnapshot *s = context;
    const int order = cp_natural_compare(
        cp_snap_text(s, s->components[left].reference),
        cp_snap_text(s, s->components[right].reference));
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

static int order_nets(const void *context, size_t left, size_t right)
{
    const CpSnapshot *s = context;
    const int order = cp_natural_compare(
        cp_snap_text(s, s->nets[left].name),
        cp_snap_text(s, s->nets[right].name));
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

static int order_numbers(const CpSnapshot *s, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int order = cp_natural_compare(
        cp_snap_text(s, s->pins[left].number),
        cp_snap_text(s, s->pins[right].number));
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

static int order_pins(const void *context, size_t left, size_t right)
{
    const CpSnapshot *s = context;
    const size_t a = s->pins[left].component;
    const size_t b = s->pins[right].component;
    return a != b ? (a < b ? -1 : 1) : order_numbers(s, left, right);
}

static int order_net_pins(const void *context, size_t left, size_t right)
{
    const CpSnapshot *s = context;
    const CpSnapPin *a = &s->pins[left];
    const CpSnapPin *b = &s->pins[right];
    if (a->net != b->net) {
        return a->net < b->net ? -1 : 1;
    }
    const int order = a->component == b->component ? 0
        : order_components(s, a->component, b->component);
    return order != 0 ? order : order_numbers(s, left, right);
}

static void find_starts(CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    size_t at = 0U;
    for (size_t i = 0U; i <= s->net_count; ++i) {
        while (at < s->pin_count && s->pins[r->net_pins[at]].net < i) {
            at++;
        }
        r->net_start[i] = at;
    }
    at = 0U;
    for (size_t i = 0U; i <= s->component_count; ++i) {
        while (at < s->pin_count && s->pins[r->pin_order[at]].component < i) {
            at++;
        }
        r->pin_start[i] = at;
    }
}

static void list_open(CpDrawings *r, size_t component)
{
    for (size_t k = r->pin_start[component]; k < r->pin_start[component + 1U];
         ++k) {
        if (cp_drawings_pin_open(r, r->pin_order[k])) {
            r->open_list[r->open_pins] = r->pin_order[k];
            r->open_pins++;
        }
    }
}

void cp_drawings_nets(CpDrawings *drawings)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    cp_index_order(drawings->component_order, s->component_count,
                   order_components, s);
    cp_index_order(drawings->net_order, s->net_count, order_nets, s);
    cp_index_order(drawings->pin_order, s->pin_count, order_pins, s);
    cp_index_order(drawings->net_pins, s->pin_count, order_net_pins, s);
    find_starts(drawings);
    drawings->unfitted = 0U;
    drawings->net_name_count = 0U;
    for (size_t i = 0U; i < drawings->file_count; ++i) {
        drawings->files[i].name_start = 0U;
        drawings->files[i].name_count = 0U;
    }
    for (size_t i = 0U; i < s->pin_count; ++i) {
        drawings->spots[i].instance = CP_RV_NONE;
        drawings->spots[i].placed = false;
        drawings->spots[i].net = 0U;
    }
    for (size_t i = 0U; i < s->component_count; ++i) {
        drawings->unfitted += s->components[i].fitted ? 0U : 1U;
    }
}

void cp_drawings_open_pins(CpDrawings *drawings)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    drawings->open_pins = 0U;
    for (size_t i = 0U; i < s->component_count; ++i) {
        list_open(drawings, drawings->component_order[i]);
    }
}

/* Places */

static size_t find_item(const CpRvMap *map, const char *uuid)
{
    for (size_t i = 0U; i < map->item_count; ++i) {
        if (map->items[i].kind == CP_RV_SYMBOL
            && cp_text_is(cp_rv_word(map, map->items[i].uuid), uuid)) {
            return i;
        }
    }
    return map->item_count;
}

/* The first pin with a number wins. Stacked pins share a place. */
static const CpRvPin *find_place(const CpRvMap *map, size_t item,
                                 const char *number)
{
    for (size_t i = 0U; i < map->pin_count; ++i) {
        if (map->pins[i].item == item
            && cp_text_is(cp_rv_word(map, map->pins[i].number), number)) {
            return &map->pins[i];
        }
    }
    return NULL;
}

static void place_pins(CpDrawings *r, size_t component, size_t item, // NOLINT(bugprone-easily-swappable-parameters)
                       int instance)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    for (size_t k = r->pin_start[component]; k < r->pin_start[component + 1U];
         ++k) {
        const size_t at = r->pin_order[k];
        const CpRvPin *pin = find_place(&r->map, item,
                                        cp_snap_text(s, s->pins[at].number));
        if (pin != NULL && !r->spots[at].placed) {
            const CpRvSpot spot = {instance, pin->x, pin->y, true,
                cp_drawings_joined((size_t)(pin - r->map.pins))};
            r->spots[at] = spot;
        }
    }
}

static void place_unit(CpDrawings *r, size_t component, const char *path,
                       size_t file)
{
    char folder[CP_INSTANCE_CAP];
    size_t split = 0U;
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        split = path[i] == '/' ? i : split;
    }
    if (split == 0U || split >= sizeof folder) {
        return;
    }
    for (size_t i = 0U; i < split; ++i) {
        folder[i] = path[i];
    }
    folder[split] = '\0';
    const int instance = cp_drawings_instance(r, folder);
    if (instance < 0 || r->instances[instance].file != file) {
        return;
    }
    const size_t item = find_item(&r->map, &path[split + 1U]);
    if (item < r->map.item_count) {
        place_pins(r, component, item, instance);
    }
}

static size_t find_object(const CpRvMap *map, const char *uuid)
{
    size_t i = 0U;
    while (i < map->item_count
           && !cp_text_is(cp_rv_word(map, map->items[i].uuid), uuid)) {
        i++;
    }
    return i;
}

/* True when the text has this word between spaces. */
static bool has_word(const char *text, const char *word) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool found = false;
    for (size_t i = 0U; text[i] != '\0' && !found; ++i) {
        size_t k = 0U;
        while (word[k] != '\0' && text[i + k] == word[k]) {
            k++;
        }
        found = (bool)(k > 0U && word[k] == '\0'
                       && (i == 0U || text[i - 1U] == ' ')
                       && (text[i + k] == ' ' || text[i + k] == '\0'));
    }
    return found;
}

/* The only use of the sheet in which the object has the reference that KiCad
 * writes in the text, or CP_RV_NONE. */
static int use_of(const CpDrawings *r, size_t item, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRvMap *map = &r->map;
    int found = CP_RV_NONE;
    size_t count = 0U;
    for (size_t i = 0U; i < map->use_count; ++i) {
        const CpRvUse *use = &map->uses[i];
        const int instance = use->item != item ? CP_RV_NONE
            : cp_drawings_instance(r, cp_rv_word(map, use->path));
        if (instance >= 0 && map->items[item].kind == CP_RV_SYMBOL
            && has_word(text, cp_rv_word(map, use->text))) {
            found = instance;
            count++;
        }
    }
    return count == 1U ? found : CP_RV_NONE;
}

void cp_drawings_rules_start(CpDrawings *drawings)
{
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    for (size_t i = 0U; i < s->finding_count; ++i) {
        drawings->rule_instance[i] = cp_drawings_instance(drawings,
            cp_snap_text(s, s->findings[i].sheet));
        drawings->rule_settled[i] = false;
        drawings->rule_shared[i] = false;
    }
}

/* KiCad can list a finding under the sheet above the sheet that has the object,
 * for example a label with one pin. A mark at that place would be wrong. The
 * sheet of the report is correct if it has the object. */
void cp_drawings_place_rules(CpDrawings *drawings, size_t file)
{
    CpDrawings *r = drawings;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    size_t first = r->instance_count;
    size_t uses = 0U;
    for (size_t i = r->instance_count; i > 0U; --i) {
        if (r->instances[i - 1U].file == file) {
            first = i - 1U;
            uses++;
        }
    }
    for (size_t i = 0U; i < s->finding_count && uses > 0U; ++i) {
        const CpSnapRange items = s->findings[i].items;
        const int told = cp_drawings_instance(r,
            cp_snap_text(s, s->findings[i].sheet));
        const size_t object = items.count == 0U || r->rule_settled[i]
            ? r->map.item_count
            : find_object(&r->map,
                          cp_snap_text(s, s->items[items.start].uuid));
        if (object >= r->map.item_count) {
            continue;
        }
        const bool own = (bool)(told >= 0 && r->instances[told].file == file);
        const int named = use_of(r, object,
                                 cp_snap_text(s, s->items[items.start].text));
        const bool sure = (bool)(own || named >= 0);
        const int known = named >= 0 ? named : told;
        r->rule_instance[i] = sure ? known : (int)first;
        r->rule_shared[i] = (bool)(!sure && uses > 1U);
        r->rule_settled[i] = sure;
    }
}

bool cp_drawings_rule_here(const CpDrawings *drawings, size_t finding, // NOLINT(bugprone-easily-swappable-parameters)
                           size_t instance)
{
    const int first = drawings->rule_instance[finding];
    return (bool)(first == (int)instance
        || (first >= 0 && drawings->rule_shared[finding]
            && drawings->instances[first].file
                == drawings->instances[instance].file));
}

bool cp_drawings_spots(CpDrawings *drawings, size_t file)
{
    if (!cp_drawings_joins(drawings, file)) {
        return false;
    }
    const CpSnapshot *s = &drawings->check.sides[0].snapshot;
    for (size_t i = 0U; i < s->component_count; ++i) {
        const CpSnapRange units = s->components[i].units;
        for (size_t k = 0U; k < units.count; ++k) {
            place_unit(drawings, i,
                       cp_snap_text(s, s->units[units.start + k].path), file);
        }
    }
    return true;
}
