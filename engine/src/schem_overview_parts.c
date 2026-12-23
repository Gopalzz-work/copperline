#include "schem_overview_draw.h"
#include "text.h"

/* The parts and the power flags of the overview itself. cp_layout_parts draws
 * each of them in a cell with a label for each net. This file moves the cells
 * into rows with space for a list below each cell. The list names the other
 * ends of the nets, so that the reader does not search for a label. */

#define PITCH ((int64_t)CP_LAYOUT_PITCH)

enum {
    FIELD_STEP = 1905000,
    HALF_FIELD = 952500,
    /* Each of up to four zones can get one more digit after the measurement. */
    SPARE = 4 * CP_DRAW_CHARACTER
};

/* The first element of a cell in each list. The elements of the cells are in
 * the order of the items. */
typedef struct {
    size_t item;
    size_t wire;
    size_t junction;
    size_t no_connect;
    size_t label;
} Mark;

/* next is the place for the next cell, and low is the end of the row. */
typedef struct {
    CpDrawing *g;
    int64_t x;
    int64_t y;
    int64_t low;
    bool fits;
} Rows;

static Mark mark_of(const CpLayout *out)
{
    const Mark mark = {out->item_count, out->wire_count, out->junction_count,
                       out->no_connect_count, out->label_count};
    return mark;
}

/* The mark after the cell. */
static Mark next_cell(const CpLayout *out, const Mark *cell)
{
    Mark end = *cell;
    while (end.wire < out->wire_count
           && out->wires[end.wire].owner.item == cell->item) {
        end.wire++;
    }
    while (end.junction < out->junction_count
           && out->junctions[end.junction].owner.item == cell->item) {
        end.junction++;
    }
    while (end.no_connect < out->no_connect_count
           && out->no_connects[end.no_connect].owner.item == cell->item) {
        end.no_connect++;
    }
    while (end.label < out->label_count
           && out->labels[end.label].owner.item == cell->item) {
        end.label++;
    }
    end.item++;
    return end;
}

static void include(CpSchemBox *box, const CpSchemBox *more)
{
    box->left = more->left < box->left ? more->left : box->left;
    box->top = more->top < box->top ? more->top : box->top;
    box->right = more->right > box->right ? more->right : box->right;
    box->bottom = more->bottom > box->bottom ? more->bottom : box->bottom;
}

static void include_field(CpSchemBox *box, const CpLayoutItem *item,
                          int64_t line, const char *text)
{
    int64_t y = item->text_y + line * FIELD_STEP;
    const CpSchemBox field = {item->text_x, y - HALF_FIELD,
        item->text_x + cp_layout_text_width(text), y + HALF_FIELD};
    include(box, &field);
}

static CpSchemBox cell_box(const CpDrawing *g, const Mark *cell,
                           const Mark *end)
{
    const CpLayoutItem *item = &g->out->items[cell->item];
    CpSchemBox box = cp_layout_item_box(g->design, item);
    if (item->kind == CP_ITEM_UNIT) {
        const CpSchemComponent *c = &g->design->components[item->index];
        include_field(&box, item, 0, c->reference);
        include_field(&box, item, 1, c->value);
    } else {
        include_field(&box, item, 1, "PWR_FLAG");
    }
    for (size_t i = cell->wire; i < end->wire; ++i) {
        const CpLayoutWire *w = &g->out->wires[i];
        const CpSchemBox from = {w->x1, w->y1, w->x1, w->y1};
        const CpSchemBox to = {w->x2, w->y2, w->x2, w->y2};
        include(&box, &from);
        include(&box, &to);
    }
    for (size_t i = cell->label; i < end->label; ++i) {
        const CpSchemBox label = cp_layout_label_box(g->design,
                                                     &g->out->labels[i]);
        include(&box, &label);
    }
    return box;
}

static void move_point(CpLayoutPoint *point, const CpSchemBox *step)
{
    point->x += step->left;
    point->y += step->top;
}

/* step has the distance in left and top. */
static void move_cell(CpLayout *out, const Mark *cell, const Mark *end,
                      const CpSchemBox *step)
{
    CpLayoutItem *item = &out->items[cell->item];
    item->x += step->left;
    item->y += step->top;
    item->text_x += step->left;
    item->text_y += step->top;
    for (size_t i = cell->wire; i < end->wire; ++i) {
        out->wires[i].x1 += step->left;
        out->wires[i].x2 += step->left;
        out->wires[i].y1 += step->top;
        out->wires[i].y2 += step->top;
    }
    for (size_t i = cell->junction; i < end->junction; ++i) {
        move_point(&out->junctions[i], step);
    }
    for (size_t i = cell->no_connect; i < end->no_connect; ++i) {
        move_point(&out->no_connects[i], step);
    }
    for (size_t i = cell->label; i < end->label; ++i) {
        out->labels[i].x += step->left;
        out->labels[i].y += step->top;
    }
}

/* Lists */

/* True if an earlier label of the cell has the net. */
static bool repeated(const CpLayout *out, const Mark *cell, size_t label)
{
    for (size_t i = cell->label; i < label; ++i) {
        if (out->labels[i].net == out->labels[label].net) {
            return true;
        }
    }
    return false;
}

/* The zones are not final during the measurement. Then a list of ends that is
 * too long can become short enough, so it needs the space of the longest one. */
static const char *reserve(const char *ends, bool measure)
{
    static const char longest[] = "--------------------------------";
    _Static_assert(sizeof longest == (size_t)CP_DRAW_NOTE_COLUMNS + 1U,
                   "one character for each column of a note");
    return measure && cp_text_is(ends, cp_draw_more) ? longest : ends;
}

/* The line of one label. It is empty if the net has no other end. */
static bool list_line(const CpDrawing *g, const Mark *cell, size_t label,
                      bool measure, char out[CP_DRAW_NOTE_CAP])
{
    size_t local = g->out->labels[label].net;
    char ends[CP_DRAW_NOTE_CAP];
    CpText text;
    cp_text_init(&text, out, CP_DRAW_NOTE_CAP);
    if (repeated(g->out, cell, label)) {
        return true;
    }
    cp_draw_other_ends(g, local - g->sheet->net_start, CP_SCHEM_NONE,
                       &g->out->items[cell->item], ends);
    if (ends[0] == '\0') {
        return true;
    }
    cp_text_add(&text, g->design->nets[local].name);
    cp_text_add(&text, " to ");
    cp_text_add(&text, reserve(ends, measure));
    return (bool)(!text.failed || cp_schem_limit(g->error, g->sheet->file));
}

/* The lines from this label that one text can have. label gets the first one of
 * the next text. */
static bool list_text(const CpDrawing *g, const Mark *cell, const Mark *end,
                      size_t *label, bool measure, CpLayoutText *out)
{
    CpText text;
    cp_zero_bytes(out, sizeof *out);
    out->size = CP_LAYOUT_TEXT_SIZE;
    cp_text_init(&text, out->text, sizeof out->text);
    for (; *label < end->label; ++*label) {
        char line[CP_DRAW_NOTE_CAP];
        if (!list_line(g, cell, *label, measure, line)) {
            return false;
        }
        size_t length = text.len;
        if (line[0] == '\0') {
            continue;
        }
        cp_text_add(&text, length > 0U ? "\n" : "");
        cp_text_add(&text, line);
        if (text.failed) {
            out->text[length] = '\0';
            return true;
        }
    }
    return true;
}

/* The size of the list below a cell. */
static bool measure_list(const CpDrawing *g, const Mark *cell, const Mark *end,
                         CpSchemBox *size)
{
    size_t label = cell->label;
    const CpSchemBox empty = {0, 0, 0, 0};
    *size = empty;
    while (label < end->label) {
        CpLayoutText text;
        if (!list_text(g, cell, end, &label, true, &text)) {
            return false;
        }
        const CpSchemBox box = cp_layout_text_box(&text);
        if (text.text[0] != '\0') {
            size->right = box.right + SPARE > size->right ? box.right + SPARE
                                                         : size->right;
            size->bottom += box.bottom;
        }
    }
    return true;
}

static bool draw_list(CpDrawing *g, const Mark *cell, const Mark *end)
{
    const CpLayoutItem *item = &g->out->items[cell->item];
    const CpSchemBox box = cell_box(g, cell, end);
    int64_t y = box.bottom + CP_LAYOUT_GRID;
    size_t label = cell->label;
    while (label < end->label) {
        CpLayoutText text;
        char number[56];
        CpText key;
        cp_text_init(&key, number, sizeof number);
        cp_text_add(&key, item->kind == CP_ITEM_UNIT ? "part " : "flag ");
        cp_text_uint(&key, (unsigned long long)item->unit);
        cp_text_char(&key, ' ');
        cp_text_uint(&key, (unsigned long long)(label - cell->label));
        if (!list_text(g, cell, end, &label, false, &text)) {
            return false;
        }
        const CpDrawText place = {CP_TEXT_NOTE,
            {"", item->kind == CP_ITEM_UNIT
                 ? g->design->components[item->index].reference
                 : g->design->nets[item->index].name, number},
            box.left, y, CP_LAYOUT_TEXT_SIZE, false};
        const CpSchemBox size = cp_layout_text_box(&text);
        if (text.text[0] != '\0' && !cp_draw_text(g, &place, text.text)) {
            return false;
        }
        y += size.bottom;
    }
    return true;
}

/* Rows */

static void start_row(Rows *rows)
{
    rows->x = rows->g->left;
    rows->y = rows->low + 2 * PITCH;
    rows->low = rows->y;
}

/* The left end of a cell at x or after it. The parts stay on the grid, so a cell
 * moves by complete steps only. */
static int64_t place_at(int64_t x, int64_t left) // NOLINT(bugprone-easily-swappable-parameters)
{
    return left + cp_draw_on_grid(x - left);
}

static bool put_cell(Rows *rows, const Mark *cell, const Mark *end)
{
    CpSchemBox list;
    if (!measure_list(rows->g, cell, end, &list)) {
        return false;
    }
    const CpSchemBox box = cell_box(rows->g, cell, end);
    int64_t width = box.right - box.left;
    width = cp_draw_on_grid(list.right > width ? list.right : width);
    if (rows->x > rows->g->left
        && place_at(rows->x, box.left) + width > rows->g->right) {
        start_row(rows);
    }
    int64_t left = place_at(rows->x, box.left);
    const CpSchemBox step = {left - box.left,
                             cp_draw_on_grid(rows->y - box.top), 0, 0};
    move_cell(rows->g->out, cell, end, &step);
    rows->fits = (bool)(rows->fits && left + width <= rows->g->right);
    rows->x = left + width + 2 * PITCH;
    int64_t low = box.bottom + step.top + CP_LAYOUT_GRID + list.bottom;
    rows->low = low > rows->low ? low : rows->low;
    return true;
}

static bool put_cells(Rows *rows, const Mark *first)
{
    const CpLayout *out = rows->g->out;
    Mark cell = *first;
    while (cell.item < out->item_count) {
        const Mark end = next_cell(out, &cell);
        if (cell.item > first->item
            && out->items[cell.item].kind != out->items[cell.item - 1U].kind) {
            start_row(rows);
        }
        if (!put_cell(rows, &cell, &end)) {
            return false;
        }
        cell = end;
    }
    return true;
}

bool cp_draw_parts(CpDrawing *g, bool *fits)
{
    const Mark first = mark_of(g->out);
    int64_t bottom = g->cursor;
    if (!cp_layout_parts(g->design, g->model.sheet, g->out, g->cursor, &bottom,
                         g->error)) {
        *fits = false;
        return (bool)(g->error->error.status == CP_STATUS_OK);
    }
    Rows rows = {g, g->left, g->cursor, g->cursor, true};
    if (!put_cells(&rows, &first)) {
        return false;
    }
    g->cursor = g->out->item_count > first.item ? rows.low + 2 * PITCH
                                                : g->cursor;
    *fits = (bool)(rows.fits && g->cursor <= g->bottom);
    Mark cell = first;
    while (*fits && cell.item < g->out->item_count) {
        const Mark end = next_cell(g->out, &cell);
        if (!draw_list(g, &cell, &end)) {
            return false;
        }
        cell = end;
    }
    return true;
}
