#include "index_rows.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "schem_harness.h"
#include "../src/text.h"

enum {
    MAX_TEXTS = 8192, POOL = 4194304, MAX_LINES = 4096, MAX_TARGETS = 2048,
    TARGET_CAP = 512
};

/* Places are in nanometres, as in the layout. */
typedef struct {
    const char *text;
    long long x;
    long long y;
    long long size;
    bool bold;
} SheetText;

static SheetText texts[MAX_TEXTS];
static size_t text_count;
static char pool[POOL];
static size_t pool_used;
static const char *column_lines[INDEX_COLUMNS][MAX_LINES];
static char targets[MAX_TARGETS][TARGET_CAP];
static const char *const head_names[INDEX_COLUMNS] = {"Pin", "Function", "Net",
                                                      "Goes to"};

/* Texts of the file */

static long long length_at(const char *text, char **end)
{
    double value = strtod(text, end);
    return (long long)(value * 1000000.0 + (value < 0.0 ? -0.5 : 0.5));
}

/* Copy a quoted text to the pool. at is after the first quotation mark. */
static const char *take_string(const char *at, const char **after)
{
    char *start = &pool[pool_used];
    while (*at != '\0' && *at != '"' && pool_used + 2U < (size_t)POOL) {
        char c = *at++;
        if (c == '\\') {
            c = *at == 'n' ? '\n' : *at;
            at++;
        }
        pool[pool_used++] = c;
    }
    pool[pool_used++] = '\0';
    *after = at;
    return start;
}

static bool read_texts(const char *sheet)
{
    const char *at = strstr(sheet, "\n\t(text \"");
    text_count = 0U;
    pool_used = 0U;
    while (at != NULL) {
        const char *after = NULL;
        char *end = NULL;
        if (text_count >= (size_t)MAX_TEXTS
            || pool_used + 65536U > (size_t)POOL) {
            return false;
        }
        SheetText *text = &texts[text_count++];
        text->text = take_string(&at[9], &after);
        const char *place = strstr(after, "(at ");
        const char *size = strstr(after, "(size ");
        const char *close = strstr(after, "\n\t)");
        const char *bold = strstr(after, "(bold yes)");
        if (place == NULL || size == NULL || close == NULL || size > close) {
            return false;
        }
        text->x = length_at(&place[4], &end);
        text->y = length_at(end, &end);
        text->size = length_at(&size[6], &end);
        text->bold = (bool)(bold != NULL && bold < close);
        at = strstr(close, "\n\t(text \"");
    }
    return true;
}

/* Tables */

static bool is_title(const SheetText *text)
{
    return (bool)(text->bold && strncmp(text->text, "Pins of ", 8U) == 0);
}

/* The bold text with this name one line below the title. */
static const SheetText *find_head(const SheetText *title, const char *name)
{
    const SheetText *best = NULL;
    for (size_t i = 0U; i < text_count; ++i) {
        const SheetText *t = &texts[i];
        if (t->bold && strcmp(t->text, name) == 0 && t->y == title->y + 2070000
            && t->x >= title->x && (best == NULL || t->x < best->x)) {
            best = t;
        }
    }
    return best;
}

/* The upper edge of the next table in this strip. */
static long long next_title(const SheetText *title)
{
    long long best = 2000000000LL;
    for (size_t i = 0U; i < text_count; ++i) {
        if (is_title(&texts[i]) && texts[i].x == title->x
            && texts[i].y > title->y && texts[i].y < best) {
            best = texts[i].y;
        }
    }
    return best;
}

/* Divide the text into the lines of its column. */
static bool take_lines(const SheetText *text, size_t column, long long top,
                       size_t *count)
{
    long long offset = text->y - top;
    size_t line = (size_t)(offset / 2070000);
    if (offset < 0 || offset % 2070000 != 0) {
        return false;
    }
    char *at = &pool[text->text - pool];
    while (at != NULL && line < (size_t)MAX_LINES) {
        char *next = strchr(at, '\n');
        if (next != NULL) {
            *next = '\0';
        }
        if (column_lines[column][line] != NULL) {
            return false;
        }
        column_lines[column][line] = at;
        line++;
        at = next == NULL ? NULL : &next[1];
    }
    *count = line > *count ? line : *count;
    return (bool)(at == NULL);
}

static const char *cell_line(size_t column, size_t line)
{
    const char *text = column_lines[column][line];
    return text == NULL ? "" : text;
}

/* A line with a pin starts a row. Join the lines of each cell with a space. */
static bool take_rows(IndexSheet *out, const char *title, size_t lines)
{
    for (size_t line = 0U; line < lines; ++line) {
        if (cell_line(0U, line)[0] == '\0') {
            if (line == 0U) {
                return false;
            }
            continue;
        }
        if (out->row_count >= (size_t)INDEX_MAX_ROWS) {
            return false;
        }
        IndexRow *row = &out->rows[out->row_count++];
        size_t end = line + 1U;
        while (end < lines && cell_line(0U, end)[0] == '\0') {
            end++;
        }
        row->title = title;
        for (size_t c = 0U; c < (size_t)INDEX_COLUMNS; ++c) {
            row->cell[c] = &pool[pool_used];
            for (size_t k = line; k < end; ++k) {
                const char *text = cell_line(c, k);
                size_t length = strlen(text);
                if (pool_used + length + 3U >= (size_t)POOL) {
                    return false;
                }
                if (length > 0U && &pool[pool_used] != row->cell[c]) {
                    pool[pool_used++] = ' ';
                }
                (void)memcpy(&pool[pool_used], text, length);
                pool_used += length;
            }
            pool[pool_used++] = '\0';
        }
    }
    return true;
}

/* The heights of the texts of one block are equal. */
static bool take_columns(IndexSheet *out, const SheetText *title,
                         const SheetText *const found[INDEX_COLUMNS],
                         size_t *lines)
{
    const long long top = title->y + 2 * 2070000LL;
    const long long end = next_title(title);
    size_t counts[INDEX_COLUMNS] = {0U};
    for (size_t i = 0U; i < text_count; ++i) {
        const SheetText *t = &texts[i];
        size_t c = 0U;
        while (c < (size_t)INDEX_COLUMNS && found[c]->x != t->x) {
            c++;
        }
        if (t->bold || c == (size_t)INDEX_COLUMNS || t->y < top || t->y >= end) {
            continue;
        }
        if (t->size < 1270000 || !take_lines(t, c, top, lines)) {
            return false;
        }
        counts[c]++;
        out->texts++;
        out->blocks = counts[c] > out->blocks ? counts[c] : out->blocks;
    }
    return true;
}

/* MSVC does not accept memset on an array of pointers to const. */
static void clear_lines(void)
{
    for (size_t c = 0U; c < (size_t)INDEX_COLUMNS; ++c) {
        for (size_t line = 0U; line < (size_t)MAX_LINES; ++line) {
            column_lines[c][line] = NULL;
        }
    }
}

static bool take_table(IndexSheet *out, const SheetText *title)
{
    static const char continued[] = ", continued";
    const SheetText *found[INDEX_COLUMNS];
    size_t lines = 0U;
    for (size_t c = 0U; c < (size_t)INDEX_COLUMNS; ++c) {
        found[c] = find_head(title, head_names[c]);
        if (found[c] == NULL
            || (c == 0U ? found[c]->x != title->x
                        : found[c]->x <= found[c - 1U]->x)) {
            out->defect = "heads of the columns";
            return false;
        }
    }
    clear_lines();
    if (!take_columns(out, title, found, &lines) || lines == 0U) {
        out->defect = "lines of the columns";
        return false;
    }
    char *name = &pool[&title->text[8] - pool];
    size_t length = strlen(name);
    if (length > sizeof continued
        && strcmp(&name[length - (sizeof continued - 1U)], continued) == 0) {
        name[length - (sizeof continued - 1U)] = '\0';
        out->continued++;
    } else {
        out->table_count++;
    }
    if (!take_rows(out, name, lines)) {
        out->defect = "rows of a table";
        return false;
    }
    return true;
}

/* The strips and the tables in the order of reading. */
static int compare_texts(const void *left, const void *right)
{
    const SheetText *a = left;
    const SheetText *b = right;
    if (a->x != b->x) {
        return a->x < b->x ? -1 : 1;
    }
    return a->y == b->y ? 0 : a->y < b->y ? -1 : 1;
}

bool index_read(const char *sheet, IndexSheet *out)
{
    (void)memset(out, 0, sizeof *out);
    out->defect = "";
    if (!read_texts(sheet)) {
        out->defect = "texts of the sheet";
        return false;
    }
    qsort(texts, text_count, sizeof texts[0], compare_texts);
    for (size_t i = 0U; i < text_count; ++i) {
        out->omitted = (bool)(out->omitted || strcmp(texts[i].text,
            "Pin index: not on this sheet.\nSee the review drawings.") == 0);
    }
    for (size_t i = 0U; i < text_count; ++i) {
        if (is_title(&texts[i]) && !take_table(out, &texts[i])) {
            return false;
        }
    }
    return true;
}

/* Comparison with the graph */

static bool starts_with(const char *text, const char *prefix)
{
    size_t length = strlen(prefix);
    return (bool)(strncmp(text, prefix, length) == 0 && text[length] >= '0'
                  && text[length] <= '9');
}

static const CpSchemRecordPin *record_of(size_t component, const char *number)
{
    const CpSchematic *d = &harness.design;
    const CpSchemPart *part = &d->parts[d->components[component].part];
    for (size_t i = 0U; i < part->record_pin_count; ++i) {
        if (strcmp(d->record_pins[part->record_pin_start + i].number,
                   number) == 0) {
            return &d->record_pins[part->record_pin_start + i];
        }
    }
    return NULL;
}

static bool is_supply(int net)
{
    const CpSchematic *d = &harness.design;
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &d->graph.pins[i];
        const CpSchemRecordPin *record = pin->net_index != net ? NULL
            : record_of(pin->component_index, pin->number);
        if (record != NULL && (record->type == CP_PIN_POWER_IN
                               || record->type == CP_PIN_POWER_OUT)) {
            return true;
        }
    }
    for (size_t i = 0U; i < harness.plan.power_flag_count; ++i) {
        if (strcmp(harness.plan.power_flags[i], d->graph.nets[net].name) == 0) {
            return true;
        }
    }
    return false;
}

/* The number of instances of the sheet, and of those with a supply at the same
 * pin. One drawing is for all of them. */
static void count_supplies(size_t sheet, size_t pin, size_t counts[2])
{
    const CpSchematic *d = &harness.design;
    const CpCircuitPin *own = &d->graph.pins[pin];
    const char *name =
        d->graph.components[own->component_index].display_reference;
    counts[0] = 0U;
    counts[1] = 0U;
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        const CpCircuitPin *same = &d->graph.pins[i];
        const size_t component = same->component_index;
        if (d->instances[d->components[component].instance].sheet == sheet
            && strcmp(same->number, own->number) == 0
            && strcmp(d->graph.components[component].display_reference,
                      name) == 0) {
            counts[0]++;
            counts[1] += is_supply(same->net_index) ? 1U : 0U;
        }
    }
}

/* The references of the component in each instance of its sheet, by its group
 * path and its name. */
static void all_references(size_t sheet, size_t component, char *out,
                           size_t cap)
{
    const CpSchematic *d = &harness.design;
    const char *name = d->graph.components[component].display_reference;
    size_t used = 0U;
    out[0] = '\0';
    for (size_t i = 0U; i < d->instance_count; ++i) {
        for (size_t k = 0U; k < d->graph.component_count; ++k) {
            if (d->instances[i].sheet == sheet && d->components[k].instance == i
                && strcmp(d->graph.components[k].display_reference, name) == 0
                && used < cap) {
                used += (size_t)snprintf(&out[used], cap - used, "%s%s",
                    used == 0U ? "" : "/", d->components[k].reference);
            }
        }
    }
}

/* The net of the pin with the same name and number in another instance. */
static bool leaves_sheet(size_t sheet, size_t pin)
{
    const CpSchematic *d = &harness.design;
    const CpCircuitPin *own = &d->graph.pins[pin];
    const char *name =
        d->graph.components[own->component_index].display_reference;
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        const CpCircuitPin *same = &d->graph.pins[i];
        const size_t instance = d->components[same->component_index].instance;
        if (d->instances[instance].sheet != sheet || same->net_index < 0
            || strcmp(same->number, own->number) != 0
            || strcmp(d->graph.components[same->component_index]
                          .display_reference, name) != 0) {
            continue;
        }
        for (size_t k = 0U; k < d->graph.pin_count; ++k) {
            if (d->graph.pins[k].net_index == same->net_index
                && d->components[d->graph.pins[k].component_index].instance
                    != instance) {
                return true;
            }
        }
    }
    return false;
}

/* Each target that the row must have, in any order. */
static size_t expected_targets(size_t sheet, size_t pin)
{
    const CpSchematic *d = &harness.design;
    const bool reused = (bool)(d->sheets[sheet].instance_count > 1U);
    size_t count = 0U;
    for (size_t i = 0U; i < d->graph.pin_count && count + 1U < MAX_TARGETS;
         ++i) {
        const CpCircuitPin *p = &d->graph.pins[i];
        const CpSchemComponent *c = &d->components[p->component_index];
        const char *state = c->fitted ? "" : " (not fitted)";
        if (i == pin || p->net_index != d->graph.pins[pin].net_index
            || (reused && c->instance != d->sheets[sheet].first)) {
            continue;
        }
        if (reused) {
            char names[TARGET_CAP / 2];
            all_references(sheet, p->component_index, names, sizeof names);
            (void)snprintf(targets[count++], TARGET_CAP, "%s.%s%s", names,
                           p->number, state);
        } else {
            (void)snprintf(targets[count++], TARGET_CAP, "%s.%s p%zu%s",
                c->reference, p->number, c->instance + 1U, state);
        }
    }
    if (reused && leaves_sheet(sheet, pin)) {
        (void)snprintf(targets[count++], TARGET_CAP, "other sheets");
    }
    if (count == 0U) {
        (void)snprintf(targets[count++], TARGET_CAP, "no other pin");
    }
    return count;
}

/* Remove each target of the cell from the expected ones. */
static bool same_targets(const char *cell, size_t count)
{
    size_t left = count;
    while (cell[0] != '\0') {
        const char *end = strstr(cell, ", ");
        size_t length = end == NULL ? strlen(cell) : (size_t)(end - cell);
        size_t i = 0U;
        while (i < left && (strncmp(targets[i], cell, length) != 0
                            || targets[i][length] != '\0')) {
            i++;
        }
        if (i == left) {
            return false;
        }
        left--;
        (void)memmove(targets[i], targets[left], TARGET_CAP);
        cell = end == NULL ? &cell[length] : &end[2];
    }
    return (bool)(left == 0U);
}

static const char *compare_row(size_t sheet, size_t component,
                               const IndexRow *row, size_t *mixed)
{
    const CpSchematic *d = &harness.design;
    const CpSchemRecordPin *record = record_of(component, row->cell[0]);
    size_t pin = 0U;
    while (pin < d->graph.pin_count
           && (d->graph.pins[pin].component_index != component
               || strcmp(d->graph.pins[pin].number, row->cell[0]) != 0)) {
        pin++;
    }
    if (record == NULL || strcmp(record->function, row->cell[1]) != 0) {
        return "function of a pin";
    }
    int net = pin < d->graph.pin_count ? d->graph.pins[pin].net_index : -1;
    if (net < 0) {
        const bool marked = (bool)(pin < d->graph.pin_count
                                   && d->no_connect[pin]);
        return strcmp(row->cell[2], marked ? "not used" : "open") == 0
            && row->cell[3][0] == '\0' ? "" : "open pin";
    }
    int local = cp_schem_local_net(d, &d->sheets[sheet], (size_t)net);
    if (local < 0 || strcmp(d->nets[local].name, row->cell[2]) != 0) {
        return "net of a pin";
    }
    size_t supplies[2];
    count_supplies(sheet, pin, supplies);
    *mixed += supplies[1] > 0U && supplies[1] < supplies[0] ? 1U : 0U;
    if (supplies[1] == supplies[0]) {
        return strcmp(row->cell[3], "power") == 0 ? "" : "supply net";
    }
    return same_targets(row->cell[3], expected_targets(sheet, pin))
        ? "" : "other pins of the net";
}

/* Find the rows of this component. They are next to each other. */
static const char *compare_part(size_t sheet, size_t component,
                                IndexSheet *index, size_t *at)
{
    const CpSchematic *d = &harness.design;
    char title[TARGET_CAP * 2];
    all_references(sheet, component, title, sizeof title);
    const size_t count =
        d->parts[d->components[component].part].record_pin_count;
    for (size_t i = 0U; i < count; ++i) {
        const IndexRow *row = &index->rows[*at + i];
        if (*at + i >= index->row_count || strcmp(row->title, title) != 0) {
            return "rows of a part";
        }
        if (i > 0U && cp_natural_compare(row[-1].cell[0], row->cell[0]) >= 0) {
            return "order of the pins";
        }
        const char *result = compare_row(sheet, component, row,
                                         &index->mixed);
        if (result[0] != '\0') {
            return result;
        }
    }
    *at += count;
    return "";
}

static bool needs_table(size_t component)
{
    const CpSchematic *d = &harness.design;
    const char *reference = d->components[component].reference;
    return (bool)(!starts_with(reference, "TP")
        && (d->parts[d->components[component].part].record_pin_count > 2U
            || starts_with(reference, "J") || starts_with(reference, "P")
            || starts_with(reference, "CN") || starts_with(reference, "CON")));
}

/* The component of the sheet with a table after the last one. */
static size_t next_part(size_t sheet, const char *last)
{
    const CpSchematic *d = &harness.design;
    size_t best = d->graph.component_count;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const char *reference = d->components[i].reference;
        if (d->components[i].instance == d->sheets[sheet].first
            && needs_table(i)
            && (last == NULL || cp_natural_compare(reference, last) > 0)
            && (best == d->graph.component_count
                || cp_natural_compare(reference,
                       d->components[best].reference) < 0)) {
            best = i;
        }
    }
    return best;
}

const char *index_compare(size_t sheet, IndexSheet *out)
{
    const CpSchematic *d = &harness.design;
    const HarnessFile *file = harness_file(d->sheets[sheet].file);
    if (file == NULL || !index_read(&harness.store[file->start], out)) {
        return file == NULL ? "file" : out->defect;
    }
    size_t at = 0U;
    size_t tables = 0U;
    size_t part = next_part(sheet, NULL);
    while (part < d->graph.component_count
           && d->sheets[sheet].style == CP_STYLE_DETAIL && !out->omitted) {
        const char *result = compare_part(sheet, part, out, &at);
        if (result[0] != '\0') {
            return result;
        }
        tables++;
        part = next_part(sheet, d->components[part].reference);
    }
    return at == out->row_count && tables == out->table_count
        ? "" : "a table without a part";
}
