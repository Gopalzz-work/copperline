#include "fab_table.h"
#include "text.h"

void cp_fab_table_init(CpFabTable *table, const char *text, size_t len)
{
    bool mark = (bool)(len >= 3U && text[0] == '\xEF' && text[1] == '\xBB' && text[2] == '\xBF');
    table->text = text;
    table->len = len;
    table->pos = mark ? 3U : 0U;
    table->line = 1U;
}

static bool line_end(const CpFabTable *table)
{
    return (bool)(table->pos >= table->len || table->text[table->pos] == '\n'
                  || table->text[table->pos] == '\r');
}

static bool put(char *cell, size_t *used, char c)
{
    if (*used + 1U >= (size_t)CP_FAB_CELL_CAP || c == '\0') {
        return false;
    }
    cell[*used] = c;
    (*used)++;
    return true;
}

/* Read the inside of a quoted cell. Two quotes are one quote. */
static bool quoted(CpFabTable *table, char *cell, size_t *used)
{
    table->pos++;
    while (table->pos < table->len) {
        char c = table->text[table->pos];
        table->pos++;
        if (c == '"' && (table->pos >= table->len || table->text[table->pos] != '"')) {
            return true;
        }
        table->pos += c == '"' ? 1U : 0U;
        table->line += c == '\n' ? 1U : 0U;
        if (!put(cell, used, c)) {
            return false;
        }
    }
    return false;
}

static bool read_cell(CpFabTable *table, char *cell)
{
    size_t used = 0U;
    bool ok = true;
    if (table->pos < table->len && table->text[table->pos] == '"') {
        ok = (bool)(quoted(table, cell, &used)
                    && (line_end(table) || table->text[table->pos] == ','));
    } else {
        while (ok && !line_end(table) && table->text[table->pos] != ',') {
            ok = put(cell, &used, table->text[table->pos]);
            table->pos++;
        }
    }
    cell[used] = '\0';
    return ok;
}

CpFabRowStatus cp_fab_table_next(CpFabTable *table, CpFabRow *row)
{
    row->count = 0U;
    while (table->pos < table->len && line_end(table)) {
        table->line += table->text[table->pos] == '\n' ? 1U : 0U;
        table->pos++;
    }
    if (table->pos >= table->len) {
        return CP_FAB_ROW_END;
    }
    for (size_t i = 0U; i < (size_t)CP_FAB_MAX_COLUMNS; ++i) {
        if (!read_cell(table, row->cells[i])) {
            return CP_FAB_ROW_BAD;
        }
        row->count++;
        if (line_end(table)) {
            return CP_FAB_ROW_OK;
        }
        table->pos++;
    }
    return CP_FAB_ROW_BAD;
}

const char *cp_fab_row_problem(const CpFabTable *table)
{
    return table->pos > 0U && table->text[table->pos - 1U] == '"'
        ? "A cell has text after its quote. KiCad does not double a quote in a value, so remove the quote from the value of the part."
        : "A row of the table is not valid.";
}

size_t cp_fab_column(const CpFabRow *header, const char *name, const char *other)
{
    for (size_t i = 0U; i < header->count; ++i) {
        if (cp_text_is(header->cells[i], name) || cp_text_is(header->cells[i], other)) {
            return i;
        }
    }
    return CP_FAB_MAX_COLUMNS;
}
