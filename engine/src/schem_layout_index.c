#include "schem_layout_index.h"
#include "text.h"

/* The tables fill strips from the top to the bottom. The last strip ends at the
 * right side of the page. A row is never divided between two strips. */

enum {
    COLUMNS = 4,
    CHARACTER = 1300000,
    LINE = 2070000,            /* The step between two lines of one text. */
    STRIP_GAP = 2 * CP_LAYOUT_PITCH,
    HEAD_LINES = 2,
    CELL_CAP = 65536,
    CELL_COLUMNS = 36,         /* A longer cell continues on the next line. */
    TARGET_COLUMNS = 24,       /* A shorter target is never divided. */
    NAME_POOL = 65536,
    MAX_ROWS = 8192,
    KEY_CAP = CP_NAME_CAP
};

static const char *const heads[COLUMNS] = {"Pin", "Function", "Net",
                                           "Goes to"};

/* pin is an index of the record pins of the component. */
typedef struct {
    size_t component;
    size_t pin;
    size_t height;
} Row;

typedef struct {
    size_t component;
    size_t first;
    size_t count;
} Table;

/* A text that is not yet on the sheet. line is the line at its end. */
typedef struct {
    CpText text;
    char data[CP_LAYOUT_TEXT_CAP];
    size_t line;
} Column;

/* The texts of all columns start at one height, and so an empty line at the
 * start stays in a text. out is NULL to count the strips only. */
typedef struct {
    CpLayout *out;
    const Table *table;
    int64_t x;
    int64_t y;
    int64_t top;
    int64_t bottom;
    size_t strips;
    int64_t block_y;
    size_t block_lines;
    char block_key[KEY_CAP];
    Column columns[COLUMNS];
} Strip;

typedef struct {
    CpIndexRequest request;
    /* The pins of each net in the natural order of their names. */
    size_t net_pins[CP_CIRCUIT_MAX_PINS];
    /* The net has pins outside of this sheet, in one or more instances. */
    bool outside[CP_CIRCUIT_MAX_NETS];
    bool supply[CP_CIRCUIT_MAX_NETS];
    bool reused;
    char names[NAME_POOL];
    size_t name_of[CP_CIRCUIT_MAX_COMPONENTS];
    Table tables[CP_CIRCUIT_MAX_COMPONENTS];
    size_t table_count;
    Row rows[MAX_ROWS];
    size_t row_count;
    size_t limits[COLUMNS];
    int64_t widths[COLUMNS];
    int64_t width;
    char cells[COLUMNS][CELL_CAP];
    const char *rest[COLUMNS];
    char lines[COLUMNS][CP_LAYOUT_TEXT_CAP];
    Strip strip;
} Index;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Index index_state;

static int64_t larger(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

static int64_t up(int64_t length, int64_t step) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (length + step - 1) / step * step;
}

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

/* Names and nets */

/* The reference of the component. In a file with more than one instance, the
 * drawing is the same for all of them, so it has the reference of each one. */
static void add_references(const CpSchematic *d, size_t sheet, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                           CpText *out)
{
    const size_t first = d->sheets[sheet].first;
    const char *separator = "";
    for (size_t i = 0U; i < d->instance_count; ++i) {
        if (d->instances[i].sheet != sheet) {
            continue;
        }
        int own = i == first ? (int)component
            : cp_schem_counterpart(d, d->instances[i].path,
                  d->graph.components[component].display_reference);
        if (own >= 0) {
            cp_text_add(out, separator);
            cp_text_add(out, d->components[own].reference);
            separator = "/";
        }
    }
}

static bool find_names(Index *x)
{
    const CpSchematic *d = x->request.design;
    const CpSchemSheet *sheet = &d->sheets[x->request.sheet];
    size_t used = 0U;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        CpText text;
        cp_text_init(&text, &x->names[used], (size_t)NAME_POOL - used);
        if (d->components[i].instance == sheet->first) {
            add_references(d, x->request.sheet, i, &text);
        } else if (!x->reused) {
            cp_text_add(&text, d->components[i].reference);
        }
        if (text.failed || used + text.len + 2U > (size_t)NAME_POOL) {
            return false;
        }
        x->name_of[i] = used;
        used += text.len + 1U;
    }
    return true;
}

static int compare_pins(const CpSchematic *d, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCircuitPin *a = &d->graph.pins[left];
    const CpCircuitPin *b = &d->graph.pins[right];
    int order = cp_natural_compare(d->components[a->component_index].reference,
                                   d->components[b->component_index].reference);
    return order != 0 ? order : cp_natural_compare(a->number, b->number);
}

static void sift_pin(const CpSchematic *d, size_t *pins, size_t index, // NOLINT(bugprone-easily-swappable-parameters)
                     size_t gap)
{
    const size_t pin = pins[index];
    size_t at = index;
    while (at >= gap && compare_pins(d, pins[at - gap], pin) > 0) {
        pins[at] = pins[at - gap];
        at -= gap;
    }
    pins[at] = pin;
}

static void sort_net(Index *x, const CpCircuitNet *net)
{
    const CpSchematic *d = x->request.design;
    size_t *pins = &x->net_pins[net->pin_start];
    for (size_t i = 0U; i < net->pin_count; ++i) {
        pins[i] = d->graph.net_pins[net->pin_start + i];
    }
    for (size_t gap = net->pin_count / 2U; gap > 0U; gap /= 2U) {
        for (size_t i = gap; i < net->pin_count; ++i) {
            sift_pin(d, pins, i, gap);
        }
    }
}

/* True if the instance does not have all pins of its net. */
static bool pins_elsewhere(const CpSchematic *d, size_t instance, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCircuitNet *n = &d->graph.nets[net];
    unsigned i = 0U;
    while (i < n->pin_count
           && d->components[d->graph.pins[d->graph.net_pins[n->pin_start + i]]
                                .component_index].instance == instance) {
        i++;
    }
    return (bool)(i < n->pin_count);
}

static void find_nets(Index *x)
{
    const CpSchematic *d = x->request.design;
    for (size_t n = 0U; n < d->graph.net_count; ++n) {
        sort_net(x, &d->graph.nets[n]);
        x->outside[n] = false;
        x->supply[n] = x->request.rails[n];
        for (size_t i = 0U; i < d->instance_count && !x->outside[n]; ++i) {
            int own = d->instances[i].sheet == x->request.sheet
                ? d->instances[i].net_of[n] : CP_SCHEM_NONE;
            x->outside[n] = (bool)(own >= 0
                                   && pins_elsewhere(d, i, (size_t)own));
        }
        /* One drawing is for all instances, so all their nets are a supply. */
        for (size_t i = 0U; i < d->instance_count; ++i) {
            int own = d->instances[i].sheet == x->request.sheet
                ? d->instances[i].net_of[n] : CP_SCHEM_NONE;
            x->supply[n] = (bool)(x->supply[n]
                                  && (own < 0 || x->request.rails[own]));
        }
    }
}

/* Cells */

static void separate(CpText *text)
{
    if (text->len > 0U) {
        cp_text_add(text, ", ");
    }
}

/* Each other pin of the net. In a reused file, a pin of another sheet is not
 * the same one for all instances, so it has no name. */
static void add_targets(const Index *x, size_t pin, CpText *text)
{
    const CpSchematic *d = x->request.design;
    const size_t first = d->sheets[x->request.sheet].first;
    const int own = d->graph.pins[pin].net_index;
    const CpCircuitNet *net = &d->graph.nets[own];
    for (size_t i = 0U; i < net->pin_count && !text->failed; ++i) {
        const size_t at = x->net_pins[net->pin_start + i];
        const size_t component = d->graph.pins[at].component_index;
        const CpSchemComponent *c = &d->components[component];
        if (at == pin || (x->reused && c->instance != first)) {
            continue;
        }
        separate(text);
        cp_text_add(text, &x->names[x->name_of[component]]);
        cp_text_char(text, '.');
        cp_text_add(text, d->graph.pins[at].number);
        if (!x->reused) {
            cp_text_add(text, " p");
            cp_text_uint(text, (unsigned long long)c->instance + 1ULL);
        }
        cp_text_add(text, c->fitted ? "" : " (not fitted)");
    }
    if (x->reused && x->outside[own]) {
        separate(text);
        cp_text_add(text, "other sheets");
    }
    if (text->len == 0U) {
        cp_text_add(text, "no other pin");
    }
}

static const char *net_name(const Index *x, size_t net)
{
    const CpSchematic *d = x->request.design;
    int local = cp_schem_local_net(d, &d->sheets[x->request.sheet], net);
    return local < 0 ? d->graph.nets[net].name : d->nets[local].name;
}

/* Fill the cells of a pin, and go to their first line. */
static bool fill_row(Index *x, const Row *row)
{
    const CpSchematic *d = x->request.design;
    const CpSchemRecordPin *own = &d->record_pins[row->pin];
    int pin = cp_schem_graph_pin(d, row->component, own->number);
    int net = pin < 0 ? CP_SCHEM_NONE : d->graph.pins[pin].net_index;
    CpText text[COLUMNS];
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        cp_text_init(&text[i], x->cells[i], (size_t)CELL_CAP);
        x->rest[i] = x->cells[i];
    }
    cp_text_add(&text[0], own->number);
    cp_text_add(&text[1], own->function);
    if (net < 0) {
        cp_text_add(&text[2], pin >= 0 && d->no_connect[pin] ? "not used"
                                                             : "open");
    } else {
        cp_text_add(&text[2], net_name(x, (size_t)net));
    }
    if (net >= 0 && x->supply[net]) {
        cp_text_add(&text[3], "power");
    } else if (net >= 0) {
        add_targets(x, (size_t)pin, &text[3]);
    }
    return (bool)!text[3].failed;
}

/* Lines */

/* The bytes of the next line. It ends after a comma if possible, then before a
 * bracket, and otherwise at a space. A word is never divided. */
static size_t line_length(const char *text, size_t limit)
{
    size_t columns = 0U;
    size_t comma = 0U;
    size_t bracket = 0U;
    size_t space = 0U;
    size_t i = 0U;
    while (text[i] != '\0' && (columns <= limit || space == 0U)) {
        if (text[i] == ' ' && i > 0U) {
            space = i;
            comma = text[i - 1U] == ',' ? i : comma;
            bracket = text[i + 1U] == '(' ? i : bracket;
        }
        columns += ((unsigned char)text[i] & 0xC0U) != 0x80U ? 1U : 0U;
        i++;
    }
    if (space == 0U || (text[i] == '\0' && columns <= limit)) {
        return i;
    }
    if (comma > 0U) {
        return comma;
    }
    return bracket > 0U ? bracket : space;
}

/* False for a line that no text can have. */
static bool next_line(const char **rest, size_t limit,
                      char out[CP_LAYOUT_TEXT_CAP])
{
    const char *text = *rest;
    const size_t end = line_length(text, limit);
    if (end + 1U >= (size_t)CP_LAYOUT_TEXT_CAP) {
        return false;
    }
    for (size_t i = 0U; i < end; ++i) {
        out[i] = text[i];
    }
    out[end] = '\0';
    *rest = &text[end + (text[end] == ' ' ? 1U : 0U)];
    return true;
}

static bool next_lines(Index *x)
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        if (!next_line(&x->rest[i], x->limits[i], x->lines[i])) {
            return false;
        }
    }
    return true;
}

static bool more_lines(const Index *x)
{
    bool more = false;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        more = (bool)(more || x->rest[i][0] != '\0');
    }
    return more;
}

/* Tables */

static bool add_rows(Index *x, size_t component)
{
    const CpSchematic *d = x->request.design;
    const CpSchemPart *part = &d->parts[d->components[component].part];
    if (x->row_count + part->record_pin_count > (size_t)MAX_ROWS) {
        return false;
    }
    Row *rows = &x->rows[x->row_count];
    for (size_t i = 0U; i < part->record_pin_count; ++i) {
        const Row row = {component, part->record_pin_start + i, 0U};
        size_t at = i;
        while (at > 0U && cp_natural_compare(
                   d->record_pins[rows[at - 1U].pin].number,
                   d->record_pins[row.pin].number) > 0) {
            rows[at] = rows[at - 1U];
            at--;
        }
        rows[at] = row;
    }
    const Table table = {component, x->row_count, part->record_pin_count};
    x->tables[x->table_count] = table;
    x->table_count++;
    x->row_count += part->record_pin_count;
    return true;
}

static bool find_tables(Index *x)
{
    x->table_count = 0U;
    x->row_count = 0U;
    for (size_t i = 0U; i < x->request.part_count; ++i) {
        if (!add_rows(x, x->request.parts[i])) {
            return false;
        }
    }
    return true;
}

static bool put_title(const Index *x, const Table *table, bool continued,
                      char out[CP_LAYOUT_TEXT_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_LAYOUT_TEXT_CAP);
    cp_text_add(&text, "Pins of ");
    cp_text_add(&text, &x->names[x->name_of[table->component]]);
    cp_text_add(&text, continued ? ", continued" : "");
    return (bool)!text.failed;
}

/* The columns of the longest word and of the longest target. */
typedef struct {
    size_t word;
    size_t target;
} Longest;

static size_t longer(size_t a, size_t b)
{
    return a > b ? a : b;
}

static void measure_targets(const char *cell, Longest *longest)
{
    size_t word = 0U;
    size_t target = 0U;
    for (size_t i = 0U; cell[i] != '\0'; ++i) {
        const bool space = (bool)(cell[i] == ' ');
        const bool next = (bool)(space && i > 0U && cell[i - 1U] == ',');
        const size_t step =
            ((unsigned char)cell[i] & 0xC0U) != 0x80U ? 1U : 0U;
        word = space ? 0U : word + step;
        target = next ? 0U : target + step;
        longest->word = longer(longest->word, word);
        longest->target = longer(longest->target, target);
    }
}

/* The lines of one row. */
static bool measure_row(Index *x, Row *row)
{
    row->height = 0U;
    if (!fill_row(x, row)) {
        return false;
    }
    while (more_lines(x)) {
        if (!next_lines(x)) {
            return false;
        }
        for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
            x->widths[i] = larger(x->widths[i],
                                  cp_layout_text_width(x->lines[i]));
        }
        row->height++;
    }
    return true;
}

/* Find the height of each row and the width of each column for the limits. */
static bool measure_lines(Index *x)
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        x->widths[i] = cp_layout_text_width(heads[i]);
    }
    for (size_t r = 0U; r < x->row_count; ++r) {
        if (!measure_row(x, &x->rows[r])) {
            return false;
        }
    }
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        x->widths[i] = up(x->widths[i], CP_LAYOUT_GRID);
    }
    return true;
}

/* The last column gets the rest of the usual region. It becomes wider for a
 * long word, and it does not divide a short target. */
static bool find_limits(Index *x, int64_t region)
{
    Longest longest = {0U, 0U};
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        x->limits[i] = (size_t)CELL_COLUMNS;
    }
    if (!measure_lines(x)) {
        return false;
    }
    for (size_t r = 0U; r < x->row_count; ++r) {
        if (!fill_row(x, &x->rows[r])) {
            return false;
        }
        measure_targets(x->cells[COLUMNS - 1], &longest);
    }
    const int64_t space = region - x->widths[0] - x->widths[1] - x->widths[2];
    const size_t target = longest.target < (size_t)TARGET_COLUMNS
        ? longest.target : (size_t)TARGET_COLUMNS;
    const size_t rest = space > 2 * (int64_t)CHARACTER
        ? (size_t)(space / CHARACTER) - 1U : 1U;
    x->limits[COLUMNS - 1] = longer(rest, longer(longest.word, target));
    return measure_lines(x);
}

/* The width of a strip: that of the columns or of the longest heading. */
static bool find_width(Index *x)
{
    x->width = 0;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        x->width += x->widths[i];
    }
    for (size_t t = 0U; t < x->table_count; ++t) {
        char title[CP_LAYOUT_TEXT_CAP];
        if (!put_title(x, &x->tables[t], true, title)) {
            return false;
        }
        x->width = larger(x->width, up(cp_layout_text_width(title),
                                       CP_LAYOUT_GRID));
    }
    return true;
}

bool cp_index_prepare(const CpIndexRequest *request)
{
    if (request == NULL || request->design == NULL || request->parts == NULL
        || request->rails == NULL
        || request->sheet >= request->design->sheet_count
        || request->part_count > (size_t)CP_CIRCUIT_MAX_COMPONENTS) {
        return false;
    }
    Index *x = &index_state;
    cp_zero_bytes(x, sizeof *x);
    x->request = *request;
    x->reused =
        (bool)(request->design->sheets[request->sheet].instance_count > 1U);
    find_nets(x);
    return (bool)(find_names(x) && find_tables(x)
                  && find_limits(x, request->width)
                  && find_width(x));
}

/* Texts */

/* The column, the line and the first pin of a text identify it in its table. No
 * place is in the key. A pin number has no space. */
static bool put_text(const Index *x, CpLayoutTextRole role, const char *column, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *key, int64_t left, int64_t y, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *data)
{
    const CpSchematic *d = x->request.design;
    CpLayoutText out;
    CpText text;
    cp_zero_bytes(&out, sizeof out);
    out.role = role;
    out.x = left;
    out.y = y;
    out.size = CP_LAYOUT_TEXT_SIZE;
    out.bold = (bool)(role == CP_TEXT_HEADING);
    cp_text_init(&text, out.key, sizeof out.key);
    cp_text_add(&text, column);
    cp_text_char(&text, ' ');
    cp_text_add(&text, key);
    cp_text_char(&text, ' ');
    cp_text_add(&text, d->graph.components[x->strip.table->component]
                           .source_component_id);
    return (bool)(!text.failed && cp_copy(out.text, sizeof out.text, data)
                  && cp_layout_add_text(x->strip.out, &out));
}

/* The heading of the table and of its columns. key names the first row of a
 * part that continues the table, and it is empty for the start. */
static bool put_heads(Index *x, const char *key)
{
    Strip *s = &x->strip;
    char title[CP_LAYOUT_TEXT_CAP];
    const int64_t top = s->y;
    s->y += (int64_t)HEAD_LINES * LINE;
    if (s->out == NULL) {
        return true;
    }
    if (!put_title(x, s->table, (bool)(key[0] != '\0'), title)
        || !put_text(x, CP_TEXT_HEADING, "title", key, s->x, top, title)) {
        return false;
    }
    int64_t left = s->x;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        if (!put_text(x, CP_TEXT_HEADING, heads[i], key, left, top + LINE,
                      heads[i])) {
            return false;
        }
        left += x->widths[i];
    }
    return true;
}

/* Put the texts of all columns on the sheet, and start new ones. */
static bool end_block(Index *x)
{
    Strip *s = &x->strip;
    int64_t left = s->x;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        Column *c = &s->columns[i];
        if (s->out != NULL && c->text.len > 0U
            && !put_text(x, CP_TEXT_INDEX, heads[i], s->block_key, left,
                         s->block_y, c->data)) {
            return false;
        }
        cp_text_init(&c->text, c->data, sizeof c->data);
        c->line = 0U;
        left += x->widths[i];
    }
    s->block_lines = 0U;
    return true;
}

/* True if a text has no space for this number of bytes in its column. */
static bool column_full(const Strip *s, size_t column, size_t bytes) // NOLINT(bugprone-easily-swappable-parameters)
{
    const Column *c = &s->columns[column];
    return (bool)(c->text.len + (s->block_lines - c->line) + bytes + 1U
                  > sizeof c->data);
}

/* Add one line to each column. All columns start a new text at the same line,
 * so that the lines of a row stay at one height. */
static bool put_lines(Index *x, size_t line, const char *number)
{
    Strip *s = &x->strip;
    bool full = false;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        full = (bool)(full || column_full(s, i, length_of(x->lines[i])));
    }
    if (full && !end_block(x)) {
        return false;
    }
    if (s->block_lines == 0U) {
        CpText key;
        cp_text_init(&key, s->block_key, sizeof s->block_key);
        cp_text_uint(&key, (unsigned long long)line);
        cp_text_char(&key, ' ');
        cp_text_add(&key, number);
        s->block_y = s->y;
    }
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        Column *c = &s->columns[i];
        while (x->lines[i][0] != '\0' && c->line < s->block_lines) {
            cp_text_char(&c->text, '\n');
            c->line++;
        }
        cp_text_add(&c->text, x->lines[i]);
    }
    s->block_lines++;
    s->y += LINE;
    return true;
}

/* A row that does not fit in the texts of the block starts a new block. */
static bool put_row(Index *x, const Row *row)
{
    Strip *s = &x->strip;
    if (s->out == NULL) {
        s->y += (int64_t)row->height * LINE;
        return true;
    }
    const char *number = x->request.design->record_pins[row->pin].number;
    bool full = false;
    if (!fill_row(x, row)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        full = (bool)(full || column_full(s, i, length_of(x->cells[i])));
    }
    if (full && !end_block(x)) {
        return false;
    }
    for (size_t line = 0U; line < row->height; ++line) {
        if (!next_lines(x) || !put_lines(x, line, number)) {
            return false;
        }
    }
    return true;
}

/* False if the row and the heads do not fit in an empty strip. */
static bool start_strip(Index *x, const Row *row)
{
    Strip *s = &x->strip;
    s->x += x->width + STRIP_GAP;
    s->y = s->top;
    s->strips++;
    return (bool)(s->top + ((int64_t)row->height + HEAD_LINES) * LINE
                  <= s->bottom);
}

static bool put_table(Index *x, const Table *table)
{
    Strip *s = &x->strip;
    s->table = table;
    for (size_t r = 0U; r < table->count; ++r) {
        const Row *row = &x->rows[table->first + r];
        const char *number = x->request.design->record_pins[row->pin].number;
        const size_t need = row->height + (r == 0U ? (size_t)HEAD_LINES : 0U);
        const bool next =
            (bool)(s->y + (int64_t)need * LINE > s->bottom);
        if (next && (!end_block(x) || !start_strip(x, row))) {
            return false;
        }
        if ((next || r == 0U) && !put_heads(x, r == 0U ? "" : number)) {
            return false;
        }
        if (!put_row(x, row)) {
            return false;
        }
    }
    s->y += LINE;
    return end_block(x);
}

/* Put all tables in the region. out is NULL to count the strips. */
static bool put_tables(Index *x, CpLayout *out, const CpSchemBox *region)
{
    Strip *s = &x->strip;
    cp_zero_bytes(s, sizeof *s);
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        cp_text_init(&s->columns[i].text, s->columns[i].data,
                     sizeof s->columns[i].data);
    }
    s->out = out;
    s->x = region->left;
    s->y = region->top;
    s->top = region->top;
    s->bottom = region->bottom;
    s->strips = 1U;
    for (size_t t = 0U; t < x->table_count; ++t) {
        if (!put_table(x, &x->tables[t])) {
            return false;
        }
    }
    return true;
}

/* The left side of the strips, or the right side of the region if a row is
 * higher than a strip. */
static int64_t left_side(Index *x, const CpSchemBox *region)
{
    if (!put_tables(x, NULL, region)) {
        return region->right;
    }
    const int64_t strips = (int64_t)x->strip.strips;
    const int64_t width = strips * x->width + (strips - 1) * STRIP_GAP;
    const int64_t usual = region->right - region->left;
    return region->right - up(larger(width, usual), CP_LAYOUT_PITCH);
}

bool cp_index_fit(CpLayout *layout)
{
    if (layout == NULL) {
        return false;
    }
    CpLayoutFrame *f = &layout->frame;
    CpSchemBox region = f->index;
    int64_t left = left_side(&index_state, &region);
    /* A wide index starts above the notes. */
    if (left < f->notes.right && region.bottom > f->notes.top - STRIP_GAP) {
        region.bottom = f->notes.top - STRIP_GAP;
        left = left_side(&index_state, &region);
    }
    if (left >= region.right || left - STRIP_GAP <= f->body.left) {
        return false;
    }
    region.left = left;
    f->index = region;
    f->body.right = left - STRIP_GAP;
    return true;
}

bool cp_index_draw(CpLayout *layout)
{
    if (layout == NULL) {
        return false;
    }
    const size_t before = layout->text_count;
    if (put_tables(&index_state, layout, &layout->frame.index)) {
        return true;
    }
    layout->text_count = before;
    return false;
}

bool cp_index_omit(CpLayout *layout)
{
    if (layout == NULL) {
        return false;
    }
    /* One line would be wider than the region. */
    CpLayoutText text = {CP_TEXT_INDEX, "omitted",
        "Pin index: not on this sheet.\nSee the review drawings.", 0, 0,
        CP_LAYOUT_TEXT_SIZE, false};
    text.x = layout->frame.index.left;
    text.y = layout->frame.index.top;
    return cp_layout_add_text(layout, &text);
}
