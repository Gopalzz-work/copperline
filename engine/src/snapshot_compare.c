#include "snapshot_compare.h"
#include "index_sort.h"
#include "status.h"
#include "text.h"

typedef struct {
    const char *name;
    CpComparePart part;
    CpDiffLevel design;
    CpDiffLevel upgrade;
} KindRule;

#define NOTE CP_LEVEL_NOTE
#define REVIEW CP_LEVEL_REVIEW
#define BLOCK CP_LEVEL_BLOCKING

/* In the order of CpDiffKind. */
static const KindRule rules[CP_DIFF_KIND_COUNT] = {
    {"sheet_missing", CP_PART_HIERARCHY, BLOCK, BLOCK},
    {"sheet_extra", CP_PART_HIERARCHY, BLOCK, BLOCK},
    {"sheet_file_changed", CP_PART_HIERARCHY, BLOCK, BLOCK},
    {"sheet_renamed", CP_PART_HIERARCHY, NOTE, BLOCK},
    {"component_missing", CP_PART_COMPONENTS, BLOCK, BLOCK},
    {"component_extra", CP_PART_COMPONENTS, BLOCK, BLOCK},
    {"units_changed", CP_PART_COMPONENTS, BLOCK, BLOCK},
    {"reference_changed", CP_PART_COMPONENTS, NOTE, BLOCK},
    {"value_changed", CP_PART_COMPONENTS, BLOCK, BLOCK},
    {"footprint_changed", CP_PART_COMPONENTS, BLOCK, BLOCK},
    {"library_changed", CP_PART_COMPONENTS, BLOCK, BLOCK},
    {"field_missing", CP_PART_FIELDS, BLOCK, BLOCK},
    {"field_extra", CP_PART_FIELDS, BLOCK, BLOCK},
    {"field_changed", CP_PART_FIELDS, BLOCK, BLOCK},
    {"fitted_changed", CP_PART_FITTED, BLOCK, BLOCK},
    {"in_bom_changed", CP_PART_FITTED, BLOCK, BLOCK},
    {"on_board_changed", CP_PART_FITTED, BLOCK, BLOCK},
    {"pin_missing", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"pin_extra", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"pin_definition_changed", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"no_connect_changed", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"net_split", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"net_joined", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"pin_moved", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"net_renamed", CP_PART_CONNECTIVITY, NOTE, BLOCK},
    {"net_name_moved", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"net_class_changed", CP_PART_CONNECTIVITY, BLOCK, BLOCK},
    {"finding_new", CP_PART_FINDINGS, BLOCK, BLOCK},
    {"finding_fixed", CP_PART_FINDINGS, NOTE, REVIEW},
    {"exclusion_added", CP_PART_FINDINGS, BLOCK, BLOCK},
    {"exclusion_removed", CP_PART_FINDINGS, BLOCK, BLOCK},
    {"rule_ignored", CP_PART_FINDINGS, BLOCK, BLOCK},
    {"rule_active", CP_PART_FINDINGS, NOTE, REVIEW},
    {"rule_setting_changed", CP_PART_FINDINGS, BLOCK, BLOCK},
    {"drawing_missing", CP_PART_DRAWINGS, BLOCK, BLOCK},
    {"drawing_extra", CP_PART_DRAWINGS, BLOCK, BLOCK},
    {"drawing_changed", CP_PART_DRAWINGS, NOTE, REVIEW},
    {"identifier_invalid", CP_PART_IDENTIFIERS, BLOCK, BLOCK},
    {"identifier_repeated", CP_PART_IDENTIFIERS, BLOCK, BLOCK},
    {"identifier_missing", CP_PART_IDENTIFIERS, BLOCK, BLOCK},
    {"identifier_added", CP_PART_IDENTIFIERS, NOTE, NOTE},
    {"object_missing", CP_PART_PLACEMENT, BLOCK, BLOCK},
    {"object_extra", CP_PART_PLACEMENT, BLOCK, BLOCK},
    {"object_moved", CP_PART_PLACEMENT, BLOCK, BLOCK},
    {"object_changed", CP_PART_PLACEMENT, BLOCK, BLOCK},
    {"lines_changed", CP_PART_PLACEMENT, REVIEW, REVIEW},
    {"object_field_changed", CP_PART_FIELDS, BLOCK, BLOCK},
    {"object_attribute_changed", CP_PART_FITTED, BLOCK, BLOCK},
    {"unit_attributes_differ", CP_PART_FITTED, BLOCK, BLOCK},
    {"file_format_only", CP_PART_FILES, NOTE, NOTE},
    {"file_changed", CP_PART_FILES, BLOCK, BLOCK},
    {"file_missing", CP_PART_FILES, BLOCK, BLOCK},
    {"file_extra", CP_PART_FILES, BLOCK, BLOCK},
    {"file_not_confirmed", CP_PART_FILES, REVIEW, REVIEW}
};

const char *cp_diff_name(CpDiffKind kind)
{
    return (size_t)kind < (size_t)CP_DIFF_KIND_COUNT ? rules[kind].name
                                                     : "unknown";
}

CpComparePart cp_diff_part(CpDiffKind kind)
{
    return (size_t)kind < (size_t)CP_DIFF_KIND_COUNT ? rules[kind].part
                                                     : CP_PART_HIERARCHY;
}

const char *cp_compare_part_name(CpComparePart part)
{
    static const char *const names[CP_PART_COUNT] = {"hierarchy",
        "components", "fields", "fitted", "connectivity", "electrical_rules",
        "drawings", "identifiers", "placement", "files", "resave"};
    return (size_t)part < (size_t)CP_PART_COUNT ? names[part] : "unknown";
}

const char *cp_finding_class_name(CpFindingClass class_of)
{
    static const char *const names[CP_FINDING_CLASSES] = {"new", "unchanged",
        "unchanged", "excluded", "fixed"};
    return (size_t)class_of < (size_t)CP_FINDING_CLASSES ? names[class_of]
                                                         : "unknown";
}

/* Differences */

void cp_compare_reset(CpComparison *c, CpComparePurpose purpose)
{
    c->purpose = purpose;
    c->stored = 0U;
    c->count = 0U;
    c->blocking = 0U;
    c->review = 0U;
    cp_zero_bytes(c->compared, sizeof c->compared);
    cp_zero_bytes(c->part_differences, sizeof c->part_differences);
    cp_zero_bytes(c->part_blocking, sizeof c->part_blocking);
    cp_zero_bytes(c->part_review, sizeof c->part_review);
    cp_zero_bytes(c->classes, sizeof c->classes);
}

/* Copy a text, or its start with "..." at the end of a character. */
static void put_text(char out[CP_COMPARE_TEXT_CAP], const char *text)
{
    if (text == NULL || cp_copy(out, (size_t)CP_COMPARE_TEXT_CAP, text)) {
        if (text == NULL) {
            out[0] = '\0';
        }
        return;
    }
    size_t end = (size_t)CP_COMPARE_TEXT_CAP - 4U;
    while (end > 0U && ((unsigned char)text[end] & 0xC0U) == 0x80U) {
        end--;
    }
    for (size_t i = 0U; i < 3U; ++i) {
        out[end + i] = '.';
    }
    out[end + 3U] = '\0';
}

/* The last item takes each difference that the list cannot keep. It is not in
 * the stored number, so it is not in a report. */
CpDifference *cp_compare_add(CpComparison *c, CpDiffKind kind,
                             const char *subject, const char *expected, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *actual)
{
    const size_t list_end = (size_t)CP_COMPARE_STORED;
    const size_t note_end = list_end / 2U;
    const KindRule *rule = &rules[kind];
    CpDiffLevel level = rule->design;
    if (c->purpose == CP_COMPARE_UPGRADE) {
        level = rule->upgrade;
    }
    CpDifference *item = &c->items[c->stored];
    c->count++;
    c->blocking += level == CP_LEVEL_BLOCKING ? 1U : 0U;
    c->review += level == CP_LEVEL_REVIEW ? 1U : 0U;
    c->part_differences[rule->part]++;
    c->part_blocking[rule->part] += level == CP_LEVEL_BLOCKING ? 1U : 0U;
    c->part_review[rule->part] += level == CP_LEVEL_REVIEW ? 1U : 0U;
    /* Notes cannot use all of the list, so a blocking item keeps a place. */
    const size_t end = level == CP_LEVEL_NOTE ? note_end : list_end;
    if (c->stored + 1U < end) {
        c->stored++;
    }
    item->kind = kind;
    item->level = level;
    put_text(item->subject, subject);
    put_text(item->expected, expected);
    put_text(item->actual, actual);
    item->path[0] = '\0';
    item->pins[0] = '\0';
    item->pin_count = 0U;
    return item;
}

typedef struct {
    const CpSnapshot *left;
    const CpSnapshot *right;
    CpCompareWork *w;
    CpComparison *c;
} Compare;

static const char *left_text(const Compare *m, CpSnapText text)
{
    return cp_snap_text(m->left, text);
}

static const char *right_text(const Compare *m, CpSnapText text)
{
    return cp_snap_text(m->right, text);
}

/* Sheets */

static int find_sheet(const CpSnapshot *s, const char *path)
{
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->sheets[i].path), path)) {
            return (int)i;
        }
    }
    return CP_SNAP_NONE;
}

static void compare_sheet(const Compare *m, const CpSnapSheet *sheet)
{
    const char *path = left_text(m, sheet->path);
    const char *name = left_text(m, sheet->name);
    const int at = find_sheet(m->right, path);
    if (at < 0) {
        put_text(cp_compare_add(m->c, CP_DIFF_SHEET_MISSING, name,
                                left_text(m, sheet->file), NULL)->path, path);
        return;
    }
    const CpSnapSheet *other = &m->right->sheets[at];
    m->c->compared[CP_PART_HIERARCHY]++;
    if (!cp_text_is(left_text(m, sheet->file), right_text(m, other->file))) {
        put_text(cp_compare_add(m->c, CP_DIFF_SHEET_FILE, name,
            left_text(m, sheet->file), right_text(m, other->file))->path,
            path);
    }
    if (!cp_text_is(name, right_text(m, other->name))) {
        put_text(cp_compare_add(m->c, CP_DIFF_SHEET_NAME, name, name,
                                right_text(m, other->name))->path, path);
    }
}

static void compare_sheets(const Compare *m)
{
    for (size_t i = 0U; i < m->left->sheet_count; ++i) {
        compare_sheet(m, &m->left->sheets[i]);
    }
    for (size_t i = 0U; i < m->right->sheet_count; ++i) {
        const CpSnapSheet *sheet = &m->right->sheets[i];
        const char *path = right_text(m, sheet->path);
        if (find_sheet(m->left, path) < 0) {
            put_text(cp_compare_add(m->c, CP_DIFF_SHEET_EXTRA,
                right_text(m, sheet->name), NULL,
                right_text(m, sheet->file))->path, path);
        }
    }
}

/* Components */

static size_t unit_owner(const CpSnapshot *s, size_t unit)
{
    /* The units are stored in the order of their components. */
    size_t low = 0U;
    size_t high = s->component_count;
    while (high - low > 1U) {
        const size_t middle = low + (high - low) / 2U;
        if (s->components[middle].units.start <= unit) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return low;
}

/* The first free component with a unit of this one. */
static int match_component(const Compare *m, const CpSnapComponent *item)
{
    for (size_t i = 0U; i < item->units.count; ++i) {
        const char *path = left_text(m,
            m->left->units[item->units.start + i].path);
        const int unit = cp_snap_find_unit(m->right, m->w->right_units, path);
        if (unit < 0) {
            continue;
        }
        const size_t owner = unit_owner(m->right, (size_t)unit);
        if (!m->w->component_used[owner]) {
            m->w->component_used[owner] = true;
            return (int)owner;
        }
    }
    return CP_SNAP_NONE;
}

/* The units with their numbers, as one text for the report. */
static void list_units(const CpSnapshot *s, const CpSnapComponent *item,
                       char out[CP_COMPARE_TEXT_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_COMPARE_TEXT_CAP);
    for (size_t i = 0U; i < item->units.count; ++i) {
        const CpSnapUnit *unit = &s->units[item->units.start + i];
        cp_text_add(&text, i == 0U ? "" : " ");
        cp_text_uint(&text, (unsigned long long)unit->number);
        cp_text_char(&text, ':');
        cp_text_add(&text, cp_snap_text(s, unit->path));
    }
}

static bool same_units(const Compare *m, const CpSnapComponent *left,
                       const CpSnapComponent *right)
{
    if (left->units.count != right->units.count) {
        return false;
    }
    for (size_t i = 0U; i < left->units.count; ++i) {
        const CpSnapUnit *unit = &m->left->units[left->units.start + i];
        const int at = cp_snap_find_unit(m->right, m->w->right_units,
                                         left_text(m, unit->path));
        if (at < 0 || (size_t)at < right->units.start
            || (size_t)at >= right->units.start + right->units.count
            || m->right->units[at].number != unit->number) {
            return false;
        }
    }
    return true;
}

static const char *component_path(const CpSnapshot *s,
                                  const CpSnapComponent *item)
{
    return item->units.count == 0U ? ""
        : cp_snap_text(s, s->units[item->units.start].path);
}

static void compare_text(const Compare *m, CpDiffKind kind,
                         const CpSnapComponent *left, CpSnapText expected, // NOLINT(bugprone-easily-swappable-parameters)
                         CpSnapText actual)
{
    if (!cp_text_is(left_text(m, expected), right_text(m, actual))) {
        put_text(cp_compare_add(m->c, kind, left_text(m, left->reference),
                                left_text(m, expected),
                                right_text(m, actual))->path,
                 component_path(m->left, left));
    }
}

static void compare_flag(const Compare *m, CpDiffKind kind,
                         const CpSnapComponent *left, bool expected, // NOLINT(bugprone-easily-swappable-parameters)
                         bool actual)
{
    if (expected != actual) {
        put_text(cp_compare_add(m->c, kind, left_text(m, left->reference),
                                expected ? "true" : "false",
                                actual ? "true" : "false")->path,
                 component_path(m->left, left));
    }
}

static int find_field(const CpSnapshot *s, const CpSnapComponent *item,
                      const char *name)
{
    for (size_t i = 0U; i < item->fields.count; ++i) {
        const size_t at = item->fields.start + i;
        if (cp_text_is(cp_snap_text(s, s->fields[at].name), name)) {
            return (int)at;
        }
    }
    return CP_SNAP_NONE;
}

static void field_difference(const Compare *m, CpDiffKind kind,
                             const CpSnapComponent *left, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *expected, const char *actual)
{
    char subject[CP_COMPARE_TEXT_CAP];
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, left_text(m, left->reference));
    cp_text_char(&text, ' ');
    cp_text_add(&text, name);
    put_text(cp_compare_add(m->c, kind, subject, expected, actual)->path,
             component_path(m->left, left));
}

static void compare_fields(const Compare *m, const CpSnapComponent *left,
                           const CpSnapComponent *right)
{
    for (size_t i = 0U; i < left->fields.count; ++i) {
        const CpSnapField *field = &m->left->fields[left->fields.start + i];
        const char *name = left_text(m, field->name);
        const char *value = left_text(m, field->value);
        const int at = find_field(m->right, right, name);
        if (at < 0) {
            field_difference(m, CP_DIFF_FIELD_MISSING, left, name, value,
                             NULL);
            continue;
        }
        const char *actual = right_text(m, m->right->fields[at].value);
        m->c->compared[CP_PART_FIELDS]++;
        if (!cp_text_is(value, actual)) {
            field_difference(m, CP_DIFF_FIELD_VALUE, left, name, value,
                             actual);
        }
    }
    for (size_t i = 0U; i < right->fields.count && m->left->all_fields; ++i) {
        const CpSnapField *field = &m->right->fields[right->fields.start + i];
        const char *name = right_text(m, field->name);
        if (find_field(m->left, left, name) < 0) {
            field_difference(m, CP_DIFF_FIELD_EXTRA, left, name, NULL,
                             right_text(m, field->value));
        }
    }
}

static void compare_component(const Compare *m, const CpSnapComponent *left,
                              const CpSnapComponent *right)
{
    m->c->compared[CP_PART_COMPONENTS]++;
    m->c->compared[CP_PART_FITTED]++;
    if (!same_units(m, left, right)) {
        CpDifference *item = cp_compare_add(m->c, CP_DIFF_UNITS,
            left_text(m, left->reference), NULL, NULL);
        put_text(item->path, component_path(m->left, left));
        list_units(m->left, left, item->expected);
        list_units(m->right, right, item->actual);
    }
    compare_text(m, CP_DIFF_REFERENCE, left, left->reference,
                 right->reference);
    compare_text(m, CP_DIFF_VALUE, left, left->value, right->value);
    compare_text(m, CP_DIFF_FOOTPRINT, left, left->footprint,
                 right->footprint);
    compare_text(m, CP_DIFF_LIBRARY, left, left->library, right->library);
    compare_flag(m, CP_DIFF_FITTED, left, left->fitted, right->fitted);
    compare_flag(m, CP_DIFF_BOM, left, left->in_bom, right->in_bom);
    compare_flag(m, CP_DIFF_BOARD_USE, left, left->on_board, right->on_board);
    compare_fields(m, left, right);
}

static void compare_components(const Compare *m)
{
    cp_zero_bytes(m->w->component_used, sizeof m->w->component_used);
    cp_index_order(m->w->right_units, m->right->unit_count,
                   cp_snap_order_unit, m->right);
    for (size_t i = 0U; i < m->left->component_count; ++i) {
        const CpSnapComponent *left = &m->left->components[i];
        const int at = match_component(m, left);
        m->w->component_map[i] = at;
        if (at < 0) {
            put_text(cp_compare_add(m->c, CP_DIFF_COMPONENT_MISSING,
                left_text(m, left->reference), left_text(m, left->value),
                NULL)->path, component_path(m->left, left));
        } else {
            compare_component(m, left, &m->right->components[at]);
        }
    }
    for (size_t i = 0U; i < m->right->component_count; ++i) {
        const CpSnapComponent *right = &m->right->components[i];
        if (!m->w->component_used[i]) {
            put_text(cp_compare_add(m->c, CP_DIFF_COMPONENT_EXTRA,
                right_text(m, right->reference), NULL,
                right_text(m, right->value))->path,
                component_path(m->right, right));
        }
    }
}

/* Pins */

static void pin_name(const CpSnapshot *s, const CpSnapPin *pin,
                     char out[CP_COMPARE_TEXT_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_COMPARE_TEXT_CAP);
    cp_text_add(&text, cp_snap_text(s, s->components[pin->component].reference));
    cp_text_char(&text, ' ');
    cp_text_add(&text, cp_snap_text(s, pin->number));
}

static void pin_difference(const Compare *m, CpDiffKind kind,
                           const CpSnapshot *s, const CpSnapPin *pin,
                           const char *expected, const char *actual) // NOLINT(bugprone-easily-swappable-parameters)
{
    char name[CP_COMPARE_TEXT_CAP];
    pin_name(s, pin, name);
    put_text(cp_compare_add(m->c, kind, name, expected, actual)->path,
             component_path(s, &s->components[pin->component]));
}

/* A side that does not state a definition gives an empty text. */
static bool same_statement(const char *left, const char *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(left[0] == '\0' || right[0] == '\0'
                  || cp_text_is(left, right));
}

static void compare_pin(const Compare *m, const CpSnapPin *left,
                        const CpSnapPin *right)
{
    m->c->compared[CP_PART_CONNECTIVITY]++;
    if (!same_statement(left_text(m, left->type),
                        right_text(m, right->type))) {
        pin_difference(m, CP_DIFF_PIN_DEFINITION, m->left, left,
                       left_text(m, left->type), right_text(m, right->type));
    } else if (!same_statement(left_text(m, left->function),
                               right_text(m, right->function))) {
        pin_difference(m, CP_DIFF_PIN_DEFINITION, m->left, left,
                       left_text(m, left->function),
                       right_text(m, right->function));
    }
    if (left->no_connect != right->no_connect) {
        pin_difference(m, CP_DIFF_NO_CONNECT, m->left, left,
                       left->no_connect ? "true" : "false",
                       right->no_connect ? "true" : "false");
    }
}

static void match_pins(const Compare *m)
{
    CpCompareWork *w = m->w;
    cp_zero_bytes(w->pin_used, sizeof w->pin_used);
    cp_index_order(w->right_pins, m->right->pin_count, cp_snap_order_pin,
                   m->right);
    for (size_t i = 0U; i < m->left->pin_count; ++i) {
        const CpSnapPin *left = &m->left->pins[i];
        const int component = w->component_map[left->component];
        w->pin_map[i] = component < 0 ? CP_SNAP_NONE
            : cp_snap_find_pin(m->right, w->right_pins, (size_t)component,
                               left_text(m, left->number));
        if (w->pin_map[i] >= 0) {
            w->pin_used[w->pin_map[i]] = true;
            compare_pin(m, left, &m->right->pins[w->pin_map[i]]);
        } else if (component >= 0) {
            pin_difference(m, CP_DIFF_PIN_MISSING, m->left, left,
                left_text(m, m->left->nets[left->net].name), NULL);
        }
    }
    for (size_t i = 0U; i < m->right->pin_count; ++i) {
        const CpSnapPin *right = &m->right->pins[i];
        if (!w->pin_used[i] && w->component_used[right->component]) {
            pin_difference(m, CP_DIFF_PIN_EXTRA, m->right, right, NULL,
                right_text(m, m->right->nets[right->net].name));
        }
    }
}

/* Nets */

static int by_number(size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

/* The expected net and then the actual net of an expected pin. */
static int order_pair(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Compare *m = context;
    int order = by_number(m->left->pins[left].net, m->left->pins[right].net);
    if (order == 0) {
        order = by_number(m->right->pins[m->w->pin_map[left]].net,
                          m->right->pins[m->w->pin_map[right]].net);
    }
    return order != 0 ? order : by_number(left, right);
}

/* The largest group first. */
static int order_group(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Compare *m = context;
    const int order = by_number(m->w->groups[right].count,
                                m->w->groups[left].count);
    return order != 0 ? order : by_number(left, right);
}

static size_t make_groups(const Compare *m)
{
    CpCompareWork *w = m->w;
    size_t mapped = 0U;
    size_t count = 0U;
    for (size_t i = 0U; i < m->left->pin_count; ++i) {
        if (w->pin_map[i] >= 0) {
            w->pin_order[mapped] = i;
            mapped++;
        }
    }
    cp_index_sort(w->pin_order, mapped, order_pair, m);
    for (size_t i = 0U; i < mapped; ++i) {
        const size_t left = m->left->pins[w->pin_order[i]].net;
        const size_t right =
            m->right->pins[w->pin_map[w->pin_order[i]]].net;
        if (count == 0U || w->groups[count - 1U].left != left
            || w->groups[count - 1U].right != right) {
            w->groups[count] = (CpNetGroup){left, right, i, 0U};
            count++;
        }
        w->groups[count - 1U].count++;
    }
    return count;
}

/* Join each expected net with the actual net that has most of its pins. Each
 * net gets at most one partner. */
static void match_nets(const Compare *m, size_t count)
{
    CpCompareWork *w = m->w;
    for (size_t i = 0U; i < m->left->net_count; ++i) {
        w->left_net[i] = CP_SNAP_NONE;
    }
    for (size_t i = 0U; i < m->right->net_count; ++i) {
        w->right_net[i] = CP_SNAP_NONE;
    }
    cp_index_order(w->group_order, count, order_group, m);
    for (size_t i = 0U; i < count; ++i) {
        const CpNetGroup *group = &w->groups[w->group_order[i]];
        if (w->left_net[group->left] < 0 && w->right_net[group->right] < 0) {
            w->left_net[group->left] = (int)group->right;
            w->right_net[group->right] = (int)group->left;
        }
    }
}

static void list_pins(const Compare *m, const CpNetGroup *group,
                      CpDifference *item)
{
    size_t used = 0U;
    item->pin_count = group->count;
    for (size_t i = 0U; i < group->count; ++i) {
        const CpSnapPin *pin =
            &m->left->pins[m->w->pin_order[group->first + i]];
        char name[CP_COMPARE_TEXT_CAP];
        CpText text;
        pin_name(m->left, pin, name);
        cp_text_init(&text, &item->pins[used], sizeof item->pins - used);
        cp_text_add(&text, used == 0U ? "" : "\n");
        cp_text_add(&text, name);
        if (text.failed) {
            item->pins[used] = '\0';
            return;
        }
        used += text.len;
    }
}

/* KiCad makes a name from the reference and the pin of one pin of the net, for
 * example "Net-(R1-Pad1)". A label can have such a text too, so the name is
 * automatic only if the net has a pin of that part. */
static bool is_from_pin(const CpSnapshot *s, const CpSnapPin *pin)
{
    static const char *const starts[] = {"unconnected-(", "Net-("};
    const char *name = cp_snap_text(s, s->nets[pin->net].name);
    const char *reference =
        cp_snap_text(s, s->components[pin->component].reference);
    for (size_t i = 0U; i < 2U; ++i) {
        size_t at = 0U;
        size_t k = 0U;
        while (starts[i][at] != '\0' && name[at] == starts[i][at]) {
            at++;
        }
        if (starts[i][at] != '\0') {
            continue;
        }
        while (reference[k] != '\0' && name[at + k] == reference[k]) {
            k++;
        }
        /* The letter of a unit can follow the reference. */
        const char next = name[at + k];
        if (reference[k] == '\0'
            && (next == '-' || (next >= 'A' && next <= 'Z'))) {
            return true;
        }
    }
    /* The plan does not know the name that KiCad gives to an open pin. */
    return cp_text_is(name, "unconnected-(no trace)");
}

static void find_automatic(const CpSnapshot *s, bool *automatic)
{
    for (size_t i = 0U; i < s->net_count; ++i) {
        automatic[i] = false;
    }
    for (size_t i = 0U; i < s->pin_count; ++i) {
        const CpSnapPin *pin = &s->pins[i];
        automatic[pin->net] = (bool)(automatic[pin->net]
                                     || is_from_pin(s, pin));
    }
}

/* A name that is now on other pins is a wrong label, also if no pin lost its
 * connection. A name that no other net has is only another name. */
static CpDiffKind name_kind(const Compare *m, const CpNetGroup *group,
                            const char *expected, const char *actual) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool moved_away = (bool)(!m->w->left_automatic[group->left]
        && cp_snap_find_net(m->right, m->w->right_names, expected) >= 0);
    const bool taken = (bool)(!m->w->right_automatic[group->right]
        && cp_snap_find_net(m->left, m->w->left_names, actual) >= 0);
    return moved_away || taken ? CP_DIFF_NET_NAME_MOVED : CP_DIFF_NET_NAME;
}

static void compare_group(const Compare *m, const CpNetGroup *group)
{
    const CpSnapNet *left = &m->left->nets[group->left];
    const CpSnapNet *right = &m->right->nets[group->right];
    const char *expected = left_text(m, left->name);
    const char *actual = right_text(m, right->name);
    if (m->w->left_net[group->left] == (int)group->right) {
        const bool automatic = (bool)(m->w->left_automatic[group->left]
                                      && m->w->right_automatic[group->right]);
        if (!automatic && !cp_text_is(expected, actual)) {
            list_pins(m, group, cp_compare_add(m->c,
                name_kind(m, group, expected, actual), expected, expected, actual));
        }
        if (!same_statement(left_text(m, left->net_class),
                            right_text(m, right->net_class))) {
            (void)cp_compare_add(m->c, CP_DIFF_NET_CLASS, expected,
                left_text(m, left->net_class), right_text(m, right->net_class));
        }
        return;
    }
    CpDiffKind kind = CP_DIFF_PIN_MOVED;
    if (m->w->right_net[group->right] < 0) {
        kind = CP_DIFF_NET_SPLIT;
    } else if (m->w->left_net[group->left] < 0) {
        kind = CP_DIFF_NET_JOINED;
    }
    list_pins(m, group, cp_compare_add(m->c, kind, expected, expected, actual));
}

void cp_compare_design(const CpSnapshot *expected, const CpSnapshot *actual,
                       CpCompareWork *work, CpComparison *comparison)
{
    if (expected == NULL || actual == NULL || work == NULL
        || comparison == NULL) {
        return;
    }
    const Compare m = {expected, actual, work, comparison};
    compare_sheets(&m);
    compare_components(&m);
    match_pins(&m);
    const size_t count = make_groups(&m);
    match_nets(&m, count);
    cp_index_order(work->left_names, expected->net_count, cp_snap_order_net,
                   expected);
    cp_index_order(work->right_names, actual->net_count, cp_snap_order_net,
                   actual);
    find_automatic(expected, work->left_automatic);
    find_automatic(actual, work->right_automatic);
    for (size_t i = 0U; i < count; ++i) {
        compare_group(&m, &work->groups[i]);
    }
}

static void compare_drawing(const Compare *m, const CpSnapFile *left,
                            const CpSnapFile *right)
{
    const char *name = left_text(m, left->name);
    const char *before = left_text(m, left->hash);
    const char *after = right_text(m, right->hash);
    m->c->compared[CP_PART_DRAWINGS]++;
    if (!cp_text_is(before, after)) {
        (void)cp_compare_add(m->c, CP_DIFF_DRAWING_CHANGED, name, before,
                             after);
    }
}

void cp_compare_drawings(const CpSnapshot *expected, const CpSnapshot *actual,
                         CpCompareWork *work, CpComparison *comparison)
{
    if (expected == NULL || actual == NULL || work == NULL
        || comparison == NULL) {
        return;
    }
    const Compare m = {expected, actual, work, comparison};
    size_t i = 0U;
    size_t k = 0U;
    cp_index_order(work->left_list, expected->drawing_count,
                   cp_snap_order_drawing, expected);
    cp_index_order(work->right_list, actual->drawing_count,
                   cp_snap_order_drawing, actual);
    while (i < expected->drawing_count || k < actual->drawing_count) {
        const CpSnapFile *left = i < expected->drawing_count
            ? &expected->drawings[work->left_list[i]] : NULL;
        const CpSnapFile *right = k < actual->drawing_count
            ? &actual->drawings[work->right_list[k]] : NULL;
        int order = left == NULL ? 1 : -1;
        if (left != NULL && right != NULL) {
            order = cp_string_compare(left_text(&m, left->name),
                                      right_text(&m, right->name));
        }
        if (order == 0) {
            compare_drawing(&m, left, right);
        } else if (order < 0) {
            (void)cp_compare_add(comparison, CP_DIFF_DRAWING_MISSING,
                left_text(&m, left->name), left_text(&m, left->name), NULL);
        } else {
            (void)cp_compare_add(comparison, CP_DIFF_DRAWING_EXTRA,
                right_text(&m, right->name), NULL,
                right_text(&m, right->name));
        }
        i += order <= 0 ? 1U : 0U;
        k += order >= 0 ? 1U : 0U;
    }
}
