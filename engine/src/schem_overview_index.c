#include "schem_overview_draw.h"
#include "text.h"

/* The names of the ends of a net, and the two tables of an overview: the paths
 * that are not one straight wire, and the pins of the controller. All content
 * comes from the graph that KiCad must confirm before publication. */

#define STRIP_GAP (2 * (int64_t)CP_LAYOUT_PITCH)

enum {
    COLUMNS = 4,
    CELL_CAP = 65536,
    CELL_COLUMNS = 36, /* A longer cell continues on the next line. */
    KEY_CAP = CP_NAME_CAP + 24
};

typedef struct {
    int64_t x;
    int64_t y;
} Place;

typedef enum {
    ENDS_ALL = 0,
    ENDS_FROM = 1,
    ENDS_TO = 2
} EndKind;

/* Without one pin of a block or the pins of one part, which are the end that
 * the reader already sees. */
typedef struct {
    size_t net;
    int without;
    const CpLayoutItem *part;
    EndKind kind;
} EndQuery;

/* Ends */

/* KiCad divides the frame of a drawing into zones of 50 mm, with numbers from
 * the left and letters from the top. The frame is 10 mm from the edge. */
static void add_zone(CpText *text, const Place *at)
{
    const int64_t frame = 10000000;
    const int64_t zone = 50000000;
    int64_t column = at->x > frame ? (at->x - frame) / zone : 0;
    int64_t row = at->y > frame ? (at->y - frame) / zone : 0;
    cp_text_add(text, " (");
    /* A place that is not final can be below the last zone. */
    cp_text_char(text, (char)('A' + (int)(row < 25 ? row : 25)));
    cp_text_uint(text, (unsigned long long)column + 1ULL);
    cp_text_char(text, ')');
}

static void separate(CpText *text)
{
    if (text->len > 0U) {
        cp_text_add(text, ", ");
    }
}

/* The pin of the unit with this number, or NULL. */
static const CpSchemSymbolPin *unit_pin(const CpSchematic *d,
                                        const CpLayoutItem *item,
                                        const char *number)
{
    const CpSchemPart *part = &d->parts[d->components[item->index].part];
    for (size_t i = 0U; i < part->symbol_pin_count; ++i) {
        const CpSchemSymbolPin *pin =
            &d->symbol_pins[part->symbol_pin_start + i];
        if ((pin->unit == 0U || pin->unit == item->unit)
            && cp_text_is(d->record_pins[pin->record].number, number)) {
            return pin;
        }
    }
    return NULL;
}

/* The place of a pin of a part on this sheet. */
static Place part_place(const CpDrawing *g, size_t pin)
{
    const CpCircuitPin *own = &g->design->graph.pins[pin];
    Place place = {0, 0};
    for (size_t i = 0U; i < g->out->item_count; ++i) {
        const CpLayoutItem *item = &g->out->items[i];
        const CpSchemSymbolPin *at = item->kind == CP_ITEM_UNIT
            && item->index == own->component_index
            ? unit_pin(g->design, item, own->number) : NULL;
        if (at != NULL) {
            place.x = item->x + at->x;
            place.y = item->y - at->y;
        }
    }
    return place;
}

static size_t graph_net(const CpDrawing *g, size_t net)
{
    return g->design->nets[g->sheet->net_start + net].net;
}

/* The next pin of a part on this sheet that has the net, from this place in
 * the list of the net. The count of the net without one. */
static unsigned next_part_pin(const CpDrawing *g, size_t net, unsigned start) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = g->design;
    const CpCircuitNet *own = &d->graph.nets[graph_net(g, net)];
    unsigned i = start;
    while (i < own->pin_count
           && d->components[d->graph.pins[d->graph.net_pins[own->pin_start + i]]
                                .component_index].instance != g->sheet->first) {
        i++;
    }
    return i;
}

static bool selected(EndKind kind, bool source)
{
    return (bool)(kind == ENDS_ALL || (kind == ENDS_FROM) == source);
}

static void add_block_ends(const CpDrawing *g, const EndQuery *query,
                           CpText *text)
{
    const CpOverviewNet *net = &g->model.nets[query->net];
    int at = net->first;
    for (size_t i = 0U; i < net->pin_count; ++i) {
        const CpOverviewPin *pin = &g->model.pins[at];
        const Place place = {g->pins[at].x, g->pins[at].y};
        if (at != query->without
            && selected(query->kind, (bool)(net->known && pin->source))) {
            separate(text);
            cp_text_add(text, cp_draw_block_name(g, pin->block));
            add_zone(text, &place);
        }
        at = pin->next;
    }
}

/* The reference of the part in each instance of a reused sheet, because the
 * drawing is the same for all of them. */
static void add_references(const CpDrawing *g, size_t component, CpText *text)
{
    const CpSchematic *d = g->design;
    bool first = true;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        if (d->instances[i].sheet != g->model.sheet) {
            continue;
        }
        int own = i == g->sheet->first ? (int)component
            : cp_schem_counterpart(d, d->instances[i].path,
                  d->graph.components[component].display_reference);
        if (own >= 0) {
            cp_text_add(text, first ? "" : "/");
            cp_text_add(text, d->components[own].reference);
            first = false;
        }
    }
}

static bool own_pin(const CpDrawing *g, const CpLayoutItem *part, size_t pin)
{
    const CpCircuitPin *p = &g->design->graph.pins[pin];
    return (bool)(part != NULL && part->kind == CP_ITEM_UNIT
                  && part->index == p->component_index
                  && unit_pin(g->design, part, p->number) != NULL);
}

static void add_part_ends(const CpDrawing *g, const EndQuery *query,
                          CpText *text)
{
    const CpSchematic *d = g->design;
    const CpOverviewNet *net = &g->model.nets[query->net];
    const CpCircuitNet *own = &d->graph.nets[graph_net(g, query->net)];
    for (unsigned i = next_part_pin(g, query->net, 0U); i < own->pin_count;
         i = next_part_pin(g, query->net, i + 1U)) {
        size_t pin = d->graph.net_pins[own->pin_start + i];
        const Place place = part_place(g, pin);
        bool source = (bool)(net->known && cp_overview_part_source(d, net, pin));
        if (!own_pin(g, query->part, pin) && selected(query->kind, source)) {
            separate(text);
            add_references(g, d->graph.pins[pin].component_index, text);
            cp_text_char(text, '.');
            cp_text_add(text, d->graph.pins[pin].number);
            add_zone(text, &place);
        }
    }
}

static void add_ends(const CpDrawing *g, const EndQuery *query, CpText *text)
{
    add_block_ends(g, query, text);
    add_part_ends(g, query, text);
}

void cp_draw_lane_ends(const CpDrawing *g, size_t net,
                       char out[CP_DRAW_NOTE_CAP])
{
    CpText text;
    CpText second;
    char to[CP_DRAW_NOTE_CAP];
    bool known = g->model.nets[net].known;
    EndQuery query = {net, CP_SCHEM_NONE, NULL, known ? ENDS_FROM : ENDS_ALL};
    cp_text_init(&text, out, CP_DRAW_NOTE_CAP);
    add_ends(g, &query, &text);
    if (known) {
        cp_text_init(&second, to, sizeof to);
        query.kind = ENDS_TO;
        add_ends(g, &query, &second);
        cp_text_add(&text, " to ");
        cp_text_add(&text, second.failed ? cp_draw_more : to);
    }
    if (text.failed) {
        cp_text_init(&text, out, CP_DRAW_NOTE_CAP);
        cp_text_add(&text, cp_draw_more);
    }
}

void cp_draw_other_ends(const CpDrawing *g, size_t net, int pin, // NOLINT(bugprone-easily-swappable-parameters)
                        const CpLayoutItem *part, char out[CP_DRAW_NOTE_CAP])
{
    CpText text;
    const EndQuery query = {net, pin, part, ENDS_ALL};
    cp_text_init(&text, out, CP_DRAW_NOTE_CAP);
    add_ends(g, &query, &text);
    if (text.failed || cp_schem_columns(out) > (size_t)CP_DRAW_NOTE_COLUMNS) {
        cp_text_init(&text, out, CP_DRAW_NOTE_CAP);
        cp_text_add(&text, cp_draw_more);
    }
}

/* Tables */

/* key identifies the row. */
typedef struct {
    char text[COLUMNS][CELL_CAP];
    const char *key;
} Cells;

typedef enum { TABLE_PATHS = 0, TABLE_PINS = 1 } TableKind;

/* component is the controller of the pin table. */
typedef struct {
    TableKind kind;
    const char *name;
    const char *title;
    const char *heads[COLUMNS];
    size_t count;
    size_t component;
} Table;

/* The text of one column that is not yet on the sheet. blank counts the empty
 * lines since the last text. */
typedef struct {
    CpText text;
    char data[CP_LAYOUT_TEXT_CAP];
    char key[KEY_CAP];
    int64_t y;
    size_t blank;
} Pending;

/* Tables fill strips from the left to the right, and then below. lowest is the
 * end of the longest strip since the last start at the left side. */
typedef struct {
    CpDrawing *g;
    const Table *table;
    int64_t widths[COLUMNS];
    int64_t width;
    int64_t x;
    int64_t top;
    int64_t y;
    int64_t limit;
    int64_t lowest;
    bool fits;
    Pending pending[COLUMNS];
} Strip;

typedef struct {
    const char *cell[COLUMNS];
    char text[COLUMNS][CP_LAYOUT_TEXT_CAP];
} Lines;

typedef struct {
    Strip strip;
    Cells cells;
    Lines lines;
    size_t pins[CP_SCHEM_MAX_RECORD_PINS];
} IndexState;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static IndexState index_state;

/* Rows. The result is false for a row that is not in the table. */

static const char *path_kind(CpOverviewRoute route)
{
    static const char *const names[] = {"", "", "power lane",
        "lane past a block", "feedback lane", "labels: a part here has it",
        "labels: more than one row", "labels: too many lanes",
        "labels: paper too small"};
    return names[(size_t)route];
}

static bool fill_path(const CpDrawing *g, size_t index, CpText text[COLUMNS],
                      const char **key)
{
    size_t net = g->by_name[index];
    if (g->routes[net] == CP_ROUTE_NONE
        || g->routes[net] == CP_ROUTE_STRAIGHT) {
        return false;
    }
    *key = g->design->nets[g->sheet->net_start + net].name;
    bool known = g->model.nets[net].known;
    EndQuery query = {net, CP_SCHEM_NONE, NULL, ENDS_FROM};
    cp_text_add(&text[0], *key);
    cp_text_add(&text[1], path_kind(g->routes[net]));
    if (known) {
        add_ends(g, &query, &text[2]);
    } else {
        cp_text_add(&text[2], "not stated");
    }
    query.kind = known ? ENDS_TO : ENDS_ALL;
    add_ends(g, &query, &text[3]);
    return true;
}

/* Pins of the controller */

/* The name of the net on the sheet of the part. The drawing of a reused sheet
 * has the nets of its first instance, so the pin at the same place there has
 * the label. */
static int own_net(const CpSchematic *d, size_t component, const char *number)
{
    const CpSchemInstance *own = &d->instances[d->components[component].instance];
    const CpSchemSheet *sheet = &d->sheets[own->sheet];
    const int same = sheet->first == d->components[component].instance
        ? (int)component
        : cp_schem_counterpart(d, d->instances[sheet->first].path,
              d->graph.components[component].display_reference);
    const int pin = same < 0 ? CP_SCHEM_NONE
        : cp_schem_graph_pin(d, (size_t)same, number);
    const int net = pin < 0 ? CP_SCHEM_NONE : d->graph.pins[pin].net_index;
    return net < 0 ? CP_SCHEM_NONE
                   : cp_schem_local_net(d, sheet, (size_t)net);
}

/* The name of the net on this sheet, or else on the sheet of the part. If a net
 * of this sheet has the same name, the path of the other sheet comes first. */
static void add_net_name(const CpDrawing *g, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                         size_t net, const char *number, CpText *text)
{
    const CpSchematic *d = g->design;
    int local = cp_schem_local_net(d, g->sheet, net);
    bool same = false;
    if (local < 0) {
        local = own_net(d, component, number);
        for (size_t i = 0U; i < g->sheet->net_count && local >= 0; ++i) {
            same = (bool)(same || cp_schem_same_name(d->nets[local].name,
                d->nets[g->sheet->net_start + i].name));
        }
    }
    if (same) {
        cp_text_add(text,
                    d->instances[d->components[component].instance].path);
        cp_text_char(text, '/');
    }
    cp_text_add(text, local < 0 ? d->graph.nets[net].name
                                : d->nets[local].name);
}

static void add_targets(const CpSchematic *d, size_t pin, CpText *text)
{
    const CpCircuitNet *net =
        &d->graph.nets[d->graph.pins[pin].net_index];
    for (unsigned i = 0U; i < net->pin_count; ++i) {
        size_t at = d->graph.net_pins[net->pin_start + i];
        const CpSchemComponent *c =
            &d->components[d->graph.pins[at].component_index];
        if (at == pin) {
            continue;
        }
        separate(text);
        cp_text_add(text, c->reference);
        cp_text_char(text, '.');
        cp_text_add(text, d->graph.pins[at].number);
        cp_text_add(text, " p");
        cp_text_uint(text, (unsigned long long)c->instance + 1ULL);
        cp_text_add(text, c->fitted ? "" : " (not fitted)");
    }
}

static bool fill_pin(const CpDrawing *g, size_t component, size_t index, // NOLINT(bugprone-easily-swappable-parameters)
                     CpText text[COLUMNS], const char **key)
{
    const CpSchematic *d = g->design;
    const CpSchemRecordPin *record = &d->record_pins[index_state.pins[index]];
    int pin = cp_schem_graph_pin(d, component, record->number);
    int net = pin < 0 ? CP_SCHEM_NONE : d->graph.pins[pin].net_index;
    *key = record->number;
    cp_text_add(&text[0], record->number);
    cp_text_add(&text[1], record->function);
    if (net < 0) {
        cp_text_add(&text[2], pin >= 0 && d->no_connect[pin] ? "not used"
                                                             : "open");
        return true;
    }
    add_net_name(g, component, (size_t)net, record->number, &text[2]);
    if (cp_overview_power_net(d, (size_t)net)) {
        cp_text_add(&text[3], "power");
    } else {
        add_targets(d, (size_t)pin, &text[3]);
    }
    if (text[3].len == 0U) {
        cp_text_add(&text[3], "no other pin");
    }
    return true;
}

/* Lines */

/* Take the next line of a cell. A word is never divided. */
static void next_line(const char **rest, char out[CP_LAYOUT_TEXT_CAP])
{
    const char *text = *rest;
    size_t columns = 0U;
    size_t end = 0U;
    size_t i = 0U;
    while (text[i] != '\0' && i + 1U < (size_t)CP_LAYOUT_TEXT_CAP
           && (columns <= (size_t)CELL_COLUMNS || end == 0U)) {
        end = text[i] == ' ' ? i : end;
        columns += ((unsigned char)text[i] & 0xC0U) != 0x80U ? 1U : 0U;
        i++;
    }
    end = end == 0U || (text[i] == '\0' && columns <= (size_t)CELL_COLUMNS)
        ? i : end;
    for (size_t k = 0U; k < end; ++k) {
        out[k] = text[k];
    }
    out[end] = '\0';
    *rest = &text[end + (text[end] == ' ' ? 1U : 0U)];
}

/* False after the last line of the row. */
static bool next_lines(Lines *lines)
{
    bool more = false;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        more = (bool)(more || lines->cell[i][0] != '\0');
        next_line(&lines->cell[i], lines->text[i]);
    }
    return more;
}

static bool fill_row(const Strip *s, size_t index, bool *used)
{
    Cells *cells = &index_state.cells;
    CpText text[COLUMNS];
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        cp_text_init(&text[i], cells->text[i], (size_t)CELL_CAP);
        index_state.lines.cell[i] = cells->text[i];
    }
    *used = s->table->kind == TABLE_PATHS
        ? fill_path(s->g, index, text, &cells->key)
        : fill_pin(s->g, s->table->component, index, text, &cells->key);
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        if (text[i].failed) {
            return cp_schem_limit(s->g->error, s->g->sheet->file);
        }
    }
    return true;
}

static void measure_lines(Strip *s, Lines *lines)
{
    while (next_lines(lines)) {
        for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
            int64_t width = cp_draw_text_width(lines->text[i]);
            s->widths[i] = width > s->widths[i] ? width : s->widths[i];
        }
    }
}

/* The width of each column is that of its longest line. */
static bool measure(Strip *s)
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        s->widths[i] = cp_draw_text_width(s->table->heads[i]);
    }
    for (size_t row = 0U; row < s->table->count; ++row) {
        bool used = false;
        if (!fill_row(s, row, &used)) {
            return false;
        }
        if (used) {
            measure_lines(s, &index_state.lines);
        }
    }
    s->width = 0;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        s->widths[i] = cp_draw_on_grid(s->widths[i]);
        s->width += s->widths[i];
    }
    int64_t title = cp_draw_text_width(s->table->title);
    s->width = title > s->width ? cp_draw_on_grid(title) : s->width;
    return true;
}

static bool flush_column(Strip *s, size_t column)
{
    Pending *p = &s->pending[column];
    int64_t x = s->x;
    for (size_t i = 0U; i < column; ++i) {
        x += s->widths[i];
    }
    const CpDrawText place = {CP_TEXT_INDEX,
        {s->table->name, s->table->heads[column], p->key}, x, p->y,
        CP_LAYOUT_TEXT_SIZE, false};
    if (p->text.len > 0U && !cp_draw_text(s->g, &place, p->data)) {
        return false;
    }
    cp_text_init(&p->text, p->data, sizeof p->data);
    p->blank = 0U;
    return true;
}

/* The space below the drawing, without the title block. */
static int64_t limit_at(const Strip *s)
{
    const CpLayoutFrame *f = &s->g->out->frame;
    return s->x + s->width <= f->title_block.left ? f->page.bottom
                                                  : f->title_block.top;
}

/* Start a strip here, or below all strips if the paper is too narrow. key names
 * the first row, and it is empty for the first strip of a table. */
static bool start_strip(Strip *s, const char *key)
{
    if (s->x + s->width > s->g->right && s->x > s->g->left) {
        s->x = s->g->left;
        s->top = s->lowest + STRIP_GAP;
    }
    s->y = s->top;
    s->limit = limit_at(s);
    s->fits = (bool)(s->x + s->width <= s->g->right
                     && s->y + (int64_t)3 * CP_DRAW_LINE <= s->limit);
    const CpDrawText title = {CP_TEXT_HEADING, {s->table->name, "title", ""},
        s->x, s->y, CP_LAYOUT_TEXT_SIZE, true};
    if (key[0] == '\0' && !cp_draw_text(s->g, &title, s->table->title)) {
        return false;
    }
    s->y += CP_DRAW_LINE;
    int64_t x = s->x;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        const CpDrawText head = {CP_TEXT_HEADING,
            {s->table->name, s->table->heads[i], key}, x, s->y,
            CP_LAYOUT_TEXT_SIZE, true};
        if (!cp_draw_text(s->g, &head, s->table->heads[i])) {
            return false;
        }
        x += s->widths[i];
    }
    s->y += CP_DRAW_LINE;
    return true;
}

static bool flush_columns(Strip *s)
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        if (!flush_column(s, i)) {
            return false;
        }
    }
    return true;
}

static bool end_strip(Strip *s)
{
    s->lowest = s->y > s->lowest ? s->y : s->lowest;
    if (!flush_columns(s)) {
        return false;
    }
    s->x += s->width + STRIP_GAP;
    return true;
}

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

/* True if a column has no space for its next line. */
static bool column_full(const Strip *s, const Lines *lines)
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        const Pending *p = &s->pending[i];
        if (p->text.len + p->blank + length_of(lines->text[i]) + 2U
            > sizeof p->data) {
            return true;
        }
    }
    return false;
}

/* Add one line to each column. key names a new text. All columns start a new
 * text at the same line, so that the lines of a row stay at one height. */
static bool put_lines(Strip *s, const Lines *lines, const char *key)
{
    if (column_full(s, lines) && !flush_columns(s)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        Pending *p = &s->pending[i];
        if (lines->text[i][0] == '\0') {
            p->blank++;
            continue;
        }
        /* Empty lines before the first one keep all columns at one height. */
        size_t feeds = p->blank;
        if (p->text.len == 0U) {
            p->y = s->y - ((int64_t)p->blank * (int64_t)CP_DRAW_LINE);
            (void)cp_copy(p->key, sizeof p->key, key);
        } else {
            feeds++;
        }
        for (size_t k = 0U; k < feeds; ++k) {
            cp_text_char(&p->text, '\n');
        }
        p->blank = 0U;
        cp_text_add(&p->text, lines->text[i]);
    }
    s->y += CP_DRAW_LINE;
    return true;
}

/* A row can continue in the next strip. */
static bool put_row(Strip *s)
{
    Lines *lines = &index_state.lines;
    for (size_t line = 0U; next_lines(lines); ++line) {
        char key[KEY_CAP];
        CpText text;
        cp_text_init(&text, key, sizeof key);
        cp_text_uint(&text, (unsigned long long)line);
        cp_text_char(&text, ' ');
        cp_text_add(&text, index_state.cells.key);
        if (s->y + CP_DRAW_LINE > s->limit
            && (!end_strip(s) || !start_strip(s, key))) {
            return false;
        }
        if (!s->fits) {
            return true;
        }
        if (!put_lines(s, lines, key)) {
            return false;
        }
    }
    return true;
}

static bool put_table(Strip *s, const Table *table)
{
    s->table = table;
    if (!measure(s) || !start_strip(s, "")) {
        return false;
    }
    for (size_t row = 0U; row < table->count && s->fits; ++row) {
        bool used = false;
        if (!fill_row(s, row, &used) || (used && !put_row(s))) {
            return false;
        }
    }
    return end_strip(s);
}

/* The two tables */

static size_t sort_pins(const CpSchematic *d, size_t component)
{
    const CpSchemPart *part = &d->parts[d->components[component].part];
    size_t *pins = index_state.pins;
    for (size_t i = 0U; i < part->record_pin_count; ++i) {
        size_t pin = part->record_pin_start + i;
        size_t at = i;
        while (at > 0U && cp_natural_compare(d->record_pins[pins[at - 1U]].number,
                                             d->record_pins[pin].number) > 0) {
            pins[at] = pins[at - 1U];
            at--;
        }
        pins[at] = pin;
    }
    return part->record_pin_count;
}

static bool put_pins(Strip *s)
{
    const CpSchematic *d = s->g->design;
    bool stated = false;
    int controller = cp_overview_controller(d, &stated);
    if (controller < 0 || d->instances[s->g->sheet->first].parent >= 0) {
        return true;
    }
    const CpSchemComponent *c = &d->components[controller];
    char title[CP_LAYOUT_TEXT_CAP];
    CpText text;
    cp_text_init(&text, title, sizeof title);
    cp_text_add(&text, "Pins of ");
    cp_text_add(&text, c->reference);
    cp_text_add(&text, ", page ");
    cp_text_uint(&text, (unsigned long long)c->instance + 1ULL);
    cp_text_add(&text, stated ? "" : ": the part with the most connected pins");
    const Table table = {TABLE_PINS, "pins", title, {"Pin", "Function", "Net", "Goes to"},
        sort_pins(d, (size_t)controller), (size_t)controller};
    return put_table(s, &table);
}

static bool put_paths(Strip *s)
{
    size_t count = 0U;
    for (size_t i = 0U; i < s->g->net_count; ++i) {
        count += s->g->routes[i] > CP_ROUTE_STRAIGHT ? 1U : 0U;
    }
    const Table table = {TABLE_PATHS, "paths", "Paths that are not one straight wire",
        {"Net", "Path", "From", "To"}, s->g->net_count, 0U};
    return count == 0U ? true : put_table(s, &table);
}

bool cp_draw_indexes(CpDrawing *g, bool *fits)
{
    Strip *s = &index_state.strip;
    cp_zero_bytes(s, sizeof *s);
    s->g = g;
    s->x = g->left;
    s->top = g->cursor;
    s->lowest = g->cursor;
    s->fits = true;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        cp_text_init(&s->pending[i].text, s->pending[i].data,
                     sizeof s->pending[i].data);
    }
    if (!put_paths(s) || (s->fits && !put_pins(s))) {
        return false;
    }
    *fits = s->fits;
    return true;
}
