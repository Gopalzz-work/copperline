#include "review.h"
#include "text.h"

/* The pins as KiCad connects them, and where each pin is on the sheets. */

const char *cp_review_net_tail(const char *name)
{
    const char *tail = name;
    size_t open = 0U;
    /* A slash inside the marks of an overline is part of the name. */
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (name[i] == '{') {
            open++;
        } else if (name[i] == '}' && open > 0U) {
            open--;
        } else if (name[i] == '/' && open == 0U && name[i + 1U] != '\0') {
            tail = &name[i + 1U];
        }
    }
    return tail;
}

bool cp_review_pin_open(const CpReview *review, size_t pin)
{
    const CpSnapshot *s = &review->check.sides[0].snapshot;
    const CpSnapPin *p = &s->pins[pin];
    return (bool)(!p->no_connect && s->nets[p->net].pins < 2U
                  && !cp_text_is(cp_snap_text(s, p->type), "no_connect"));
}

void cp_review_function(const CpReview *review, size_t pin,
                        char out[CP_NAME_CAP])
{
    const CpSnapshot *s = &review->check.sides[0].snapshot;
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

static void find_starts(CpReview *r)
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

static void list_open(CpReview *r, size_t component)
{
    for (size_t k = r->pin_start[component]; k < r->pin_start[component + 1U];
         ++k) {
        if (cp_review_pin_open(r, r->pin_order[k])) {
            r->open_list[r->open_pins] = r->pin_order[k];
            r->open_pins++;
        }
    }
}

void cp_review_nets(CpReview *review)
{
    const CpSnapshot *s = &review->check.sides[0].snapshot;
    cp_index_order(review->component_order, s->component_count,
                   order_components, s);
    cp_index_order(review->net_order, s->net_count, order_nets, s);
    cp_index_order(review->pin_order, s->pin_count, order_pins, s);
    cp_index_order(review->net_pins, s->pin_count, order_net_pins, s);
    find_starts(review);
    review->open_pins = 0U;
    review->unfitted = 0U;
    for (size_t i = 0U; i < s->pin_count; ++i) {
        review->spots[i].instance = CP_RV_NONE;
        review->spots[i].placed = false;
    }
    for (size_t i = 0U; i < s->finding_count; ++i) {
        review->rule_instance[i] = cp_review_instance(review,
            cp_snap_text(s, s->findings[i].sheet));
        review->rule_settled[i] = false;
    }
    for (size_t i = 0U; i < s->component_count; ++i) {
        review->unfitted += s->components[i].fitted ? 0U : 1U;
        list_open(review, review->component_order[i]);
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

static void place_pins(CpReview *r, size_t component, size_t item, // NOLINT(bugprone-easily-swappable-parameters)
                       int instance)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    for (size_t k = r->pin_start[component]; k < r->pin_start[component + 1U];
         ++k) {
        const size_t at = r->pin_order[k];
        const CpRvPin *pin = find_place(&r->map, item,
                                        cp_snap_text(s, s->pins[at].number));
        if (pin != NULL && !r->spots[at].placed) {
            const CpRvSpot spot = {instance, pin->x, pin->y, true};
            r->spots[at] = spot;
        }
    }
}

static void place_unit(CpReview *r, size_t component, const char *path,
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
    const int instance = cp_review_instance(r, folder);
    if (instance < 0 || r->instances[instance].file != file) {
        return;
    }
    const size_t item = find_item(&r->map, &path[split + 1U]);
    if (item < r->map.item_count) {
        place_pins(r, component, item, instance);
    }
}

static bool has_object(const CpRvMap *map, const char *uuid)
{
    for (size_t i = 0U; i < map->item_count; ++i) {
        if (cp_text_is(cp_rv_word(map, map->items[i].uuid), uuid)) {
            return true;
        }
    }
    return false;
}

/* KiCad can list a finding under the sheet above the sheet that has the object,
 * for example a label with one pin. A mark at that place would be wrong. The
 * sheet of the report is correct if it has the object. */
static void place_rules(CpReview *r, size_t file)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    size_t use = 0U;
    while (use < r->instance_count && r->instances[use].file != file) {
        use++;
    }
    for (size_t i = 0U; i < s->finding_count && use < r->instance_count;
         ++i) {
        const CpSnapRange items = s->findings[i].items;
        const int told = cp_review_instance(r,
            cp_snap_text(s, s->findings[i].sheet));
        if (items.count == 0U || r->rule_settled[i]
            || !has_object(&r->map,
                           cp_snap_text(s, s->items[items.start].uuid))) {
            continue;
        }
        const bool own = (bool)(told >= 0 && r->instances[told].file == file);
        r->rule_instance[i] = own ? told : (int)use;
        r->rule_settled[i] = own;
    }
}

void cp_review_spots(CpReview *review, size_t file)
{
    const CpSnapshot *s = &review->check.sides[0].snapshot;
    place_rules(review, file);
    for (size_t i = 0U; i < s->component_count; ++i) {
        const CpSnapRange units = s->components[i].units;
        for (size_t k = 0U; k < units.count; ++k) {
            place_unit(review, i,
                       cp_snap_text(s, s->units[units.start + k].path), file);
        }
    }
}
