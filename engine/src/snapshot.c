#include "snapshot.h"
#include "status.h"
#include "text.h"

void cp_snap_reset(CpSnapshot *s)
{
    s->sheet_count = 0U;
    s->component_count = 0U;
    s->unit_count = 0U;
    s->field_count = 0U;
    s->pin_count = 0U;
    s->net_count = 0U;
    s->finding_count = 0U;
    s->item_count = 0U;
    s->ignored_count = 0U;
    s->setting_count = 0U;
    s->drawing_count = 0U;
    s->has_findings = false;
    s->all_fields = false;
    s->digest = 0U;
    s->text[0] = '\0';
    s->text_used = 1U;
    s->overflow = false;
}

const char *cp_snap_text(const CpSnapshot *s, CpSnapText text)
{
    return text < s->text_used ? &s->text[text] : "";
}

CpSnapText cp_snap_store(CpSnapshot *s, const char *text)
{
    if (text == NULL || text[0] == '\0') {
        return 0U;
    }
    const size_t start = s->text_used;
    if (start >= sizeof s->text
        || !cp_copy(&s->text[start], sizeof s->text - start, text)) {
        s->overflow = true;
        return 0U;
    }
    size_t length = 0U;
    while (s->text[start + length] != '\0') {
        length++;
    }
    s->text_used = start + length + 1U;
    return start;
}

CpSnapText cp_snap_store_path(CpSnapshot *s, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                              const char *uuid)
{
    char joined[CP_INSTANCE_CAP + CP_UUID_CAP];
    CpText text;
    cp_text_init(&text, joined, sizeof joined);
    cp_text_add(&text, path);
    cp_text_char(&text, '/');
    cp_text_add(&text, uuid);
    if (text.failed) {
        s->overflow = true;
        return 0U;
    }
    return cp_snap_store(s, joined);
}

/* Count one more item. Return its index, or CP_SNAP_NONE. */
static int append(CpSnapshot *s, size_t *count, size_t cap)
{
    if (*count >= cap) {
        s->overflow = true;
        return CP_SNAP_NONE;
    }
    const int index = (int)*count;
    (*count)++;
    return index;
}

CpSnapSheet *cp_snap_add_sheet(CpSnapshot *s)
{
    const int at = append(s, &s->sheet_count, (size_t)CP_SNAP_MAX_SHEETS);
    if (at < 0) {
        return NULL;
    }
    cp_zero_bytes(&s->sheets[at], sizeof s->sheets[at]);
    return &s->sheets[at];
}

CpSnapComponent *cp_snap_add_component(CpSnapshot *s)
{
    const int at = append(s, &s->component_count,
                          (size_t)CP_SNAP_MAX_COMPONENTS);
    if (at < 0) {
        return NULL;
    }
    CpSnapComponent *item = &s->components[at];
    cp_zero_bytes(item, sizeof *item);
    item->fitted = true;
    item->in_bom = true;
    item->on_board = true;
    item->units.start = s->unit_count;
    item->fields.start = s->field_count;
    return item;
}

CpSnapPin *cp_snap_add_pin(CpSnapshot *s)
{
    const int at = append(s, &s->pin_count, (size_t)CP_SNAP_MAX_PINS);
    if (at < 0) {
        return NULL;
    }
    cp_zero_bytes(&s->pins[at], sizeof s->pins[at]);
    return &s->pins[at];
}

CpSnapNet *cp_snap_add_net(CpSnapshot *s)
{
    const int at = append(s, &s->net_count, (size_t)CP_SNAP_MAX_NETS);
    if (at < 0) {
        return NULL;
    }
    cp_zero_bytes(&s->nets[at], sizeof s->nets[at]);
    return &s->nets[at];
}

CpSnapFinding *cp_snap_add_finding(CpSnapshot *s)
{
    const int at = append(s, &s->finding_count, (size_t)CP_SNAP_MAX_FINDINGS);
    if (at < 0) {
        return NULL;
    }
    cp_zero_bytes(&s->findings[at], sizeof s->findings[at]);
    s->findings[at].items.start = s->item_count;
    return &s->findings[at];
}

CpSnapUnit *cp_snap_add_unit(CpSnapshot *s)
{
    if (s->component_count == 0U) {
        return NULL;
    }
    const int at = append(s, &s->unit_count, (size_t)CP_SNAP_MAX_UNITS);
    if (at < 0) {
        return NULL;
    }
    cp_zero_bytes(&s->units[at], sizeof s->units[at]);
    s->components[s->component_count - 1U].units.count++;
    return &s->units[at];
}

CpSnapField *cp_snap_add_field(CpSnapshot *s)
{
    if (s->component_count == 0U) {
        return NULL;
    }
    const int at = append(s, &s->field_count, (size_t)CP_SNAP_MAX_FIELDS);
    if (at < 0) {
        return NULL;
    }
    cp_zero_bytes(&s->fields[at], sizeof s->fields[at]);
    s->components[s->component_count - 1U].fields.count++;
    return &s->fields[at];
}

CpSnapItem *cp_snap_add_item(CpSnapshot *s)
{
    if (s->finding_count == 0U) {
        return NULL;
    }
    const int at = append(s, &s->item_count, (size_t)CP_SNAP_MAX_ITEMS);
    if (at < 0) {
        return NULL;
    }
    cp_zero_bytes(&s->items[at], sizeof s->items[at]);
    s->findings[s->finding_count - 1U].items.count++;
    return &s->items[at];
}

bool cp_snap_add_ignored(CpSnapshot *s, const char *key)
{
    const int at = append(s, &s->ignored_count, (size_t)CP_SNAP_MAX_IGNORED);
    if (at < 0) {
        return false;
    }
    s->ignored[at] = cp_snap_store(s, key);
    return (bool)!s->overflow;
}

bool cp_snap_add_setting(CpSnapshot *s, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int at = append(s, &s->setting_count, (size_t)CP_SNAP_MAX_SETTINGS);
    if (at < 0) {
        return false;
    }
    s->settings[at].name = cp_snap_store(s, name);
    s->settings[at].value = cp_snap_store(s, value);
    return (bool)!s->overflow;
}

bool cp_snap_add_drawing(CpSnapshot *s, const char *name, const char *hash) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int at = append(s, &s->drawing_count, (size_t)CP_SNAP_MAX_FILES);
    if (at < 0) {
        return false;
    }
    s->drawings[at].name = cp_snap_store(s, name);
    s->drawings[at].hash = cp_snap_store(s, hash);
    return (bool)!s->overflow;
}

/* Orders */

static int by_index(size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

static int by_text(const CpSnapshot *s, CpSnapText left, CpSnapText right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return cp_string_compare(cp_snap_text(s, left), cp_snap_text(s, right));
}

int cp_snap_order_reference(const void *snapshot, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = snapshot;
    const int order = by_text(s, s->components[left].reference,
                              s->components[right].reference);
    return order != 0 ? order : by_index(left, right);
}

int cp_snap_order_unit(const void *snapshot, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = snapshot;
    const int order = by_text(s, s->units[left].path, s->units[right].path);
    return order != 0 ? order : by_index(left, right);
}

int cp_snap_order_pin(const void *snapshot, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = snapshot;
    int order = by_index(s->pins[left].component, s->pins[right].component);
    if (order == 0) {
        order = by_text(s, s->pins[left].number, s->pins[right].number);
    }
    return order != 0 ? order : by_index(left, right);
}

int cp_snap_order_sheet(const void *snapshot, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = snapshot;
    const int order = by_text(s, s->sheets[left].path, s->sheets[right].path);
    return order != 0 ? order : by_index(left, right);
}

int cp_snap_order_ignored(const void *snapshot, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = snapshot;
    const int order = by_text(s, s->ignored[left], s->ignored[right]);
    return order != 0 ? order : by_index(left, right);
}

int cp_snap_order_net(const void *snapshot, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = snapshot;
    const int order = by_text(s, s->nets[left].name, s->nets[right].name);
    return order != 0 ? order : by_index(left, right);
}

int cp_snap_order_drawing(const void *snapshot, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = snapshot;
    const int order = by_text(s, s->drawings[left].name,
                              s->drawings[right].name);
    return order != 0 ? order : by_index(left, right);
}

static CpSnapText take(CpSnapshot *s, const CpSnapshot *source,
                       CpSnapText text)
{
    return cp_snap_store(s, cp_snap_text(source, text));
}

static bool take_items(CpSnapshot *s, const CpSnapshot *source,
                       const CpSnapFinding *from)
{
    for (size_t k = 0U; k < from->items.count; ++k) {
        CpSnapItem *item = cp_snap_add_item(s);
        if (item == NULL) {
            return false;
        }
        *item = source->items[from->items.start + k];
        item->uuid = take(s, source, item->uuid);
        item->text = take(s, source, item->text);
    }
    return true;
}

bool cp_snap_take_findings(CpSnapshot *s, const CpSnapshot *source)
{
    s->finding_count = 0U;
    s->item_count = 0U;
    s->ignored_count = 0U;
    s->setting_count = 0U;
    for (size_t i = 0U; i < source->finding_count; ++i) {
        const CpSnapFinding *from = &source->findings[i];
        CpSnapFinding *to = cp_snap_add_finding(s);
        if (to == NULL) {
            return false;
        }
        to->rule = take(s, source, from->rule);
        to->severity = take(s, source, from->severity);
        to->sheet = take(s, source, from->sheet);
        to->text = take(s, source, from->text);
        to->state = take(s, source, from->state);
        to->excluded = from->excluded;
        if (!take_items(s, source, from)) {
            return false;
        }
    }
    for (size_t i = 0U; i < source->ignored_count; ++i) {
        (void)cp_snap_add_ignored(s, cp_snap_text(source, source->ignored[i]));
    }
    for (size_t i = 0U; i < source->setting_count; ++i) {
        (void)cp_snap_add_setting(s,
            cp_snap_text(source, source->settings[i].name),
            cp_snap_text(source, source->settings[i].value));
    }
    s->has_findings = source->has_findings;
    return (bool)!s->overflow;
}

/* Searches. A search gives the first of equal items. */

int cp_snap_find_reference(const CpSnapshot *s, const size_t *order,
                           const char *reference)
{
    size_t low = 0U;
    size_t high = s->component_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (cp_string_compare(cp_snap_text(s,
                s->components[order[middle]].reference), reference) < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < s->component_count
        && cp_text_is(cp_snap_text(s, s->components[order[low]].reference),
                      reference) ? (int)order[low] : CP_SNAP_NONE;
}

int cp_snap_find_net(const CpSnapshot *s, const size_t *order,
                     const char *name)
{
    size_t low = 0U;
    size_t high = s->net_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (cp_string_compare(cp_snap_text(s, s->nets[order[middle]].name),
                              name) < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < s->net_count
        && cp_text_is(cp_snap_text(s, s->nets[order[low]].name), name)
        ? (int)order[low] : CP_SNAP_NONE;
}

int cp_snap_find_unit(const CpSnapshot *s, const size_t *order,
                      const char *path)
{
    size_t low = 0U;
    size_t high = s->unit_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (cp_string_compare(cp_snap_text(s, s->units[order[middle]].path),
                              path) < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < s->unit_count
        && cp_text_is(cp_snap_text(s, s->units[order[low]].path), path)
        ? (int)order[low] : CP_SNAP_NONE;
}

static int pin_against(const CpSnapshot *s, const CpSnapPin *pin,
                       size_t component, const char *number)
{
    const int order = by_index(pin->component, component);
    return order != 0 ? order
                      : cp_string_compare(cp_snap_text(s, pin->number), number);
}

int cp_snap_find_pin(const CpSnapshot *s, const size_t *order,
                     size_t component, const char *number)
{
    size_t low = 0U;
    size_t high = s->pin_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (pin_against(s, &s->pins[order[middle]], component, number) < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < s->pin_count
        && pin_against(s, &s->pins[order[low]], component, number) == 0
        ? (int)order[low] : CP_SNAP_NONE;
}
