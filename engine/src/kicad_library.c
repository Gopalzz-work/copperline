#include "kicad_library.h"
#include "kicad_adapter.h"
#include "requirements_internal.h"
#include "status.h"
#include "text.h"

/* The parsers here read a file that can be damaged or hostile. Each function
 * that consumes a group ends directly after the closing parenthesis. */

enum { KEYWORD_CAP = 64 };

static CpKlibStatus reader_status(const CpSexprReader *r)
{
    if (r->error == CP_SEXPR_TOKENS || r->error == CP_SEXPR_LIMIT
        || r->error == CP_SEXPR_DEPTH) {
        return CP_KLIB_LIMIT;
    }
    return CP_KLIB_MALFORMED;
}

static CpKlibStatus next(CpSexprReader *r, CpSexprToken *token)
{
    if (!cp_sexpr_reader_next(r, token)) {
        return reader_status(r);
    }
    return token->kind == CP_SEXPR_TOKEN_EOF ? CP_KLIB_MALFORMED : CP_KLIB_OK;
}

/* Read tokens until the depth is below the depth of the open group. */
static CpKlibStatus skip_group(CpSexprReader *r, unsigned depth)
{
    for (size_t step = 0U; step < r->max_tokens; ++step) {
        if (r->depth < depth) {
            return CP_KLIB_OK;
        }
        CpSexprToken token;
        CpKlibStatus status = next(r, &token);
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_LIMIT;
}

/* Read the next child of a group. END means that the group closed. A child
 * group leaves the reader after its keyword and gives CP_KLIB_OK. Atoms and
 * strings between the children are not used. */
static CpKlibStatus next_child(CpSexprReader *r, char keyword[KEYWORD_CAP])
{
    for (size_t step = 0U; step < r->max_tokens; ++step) {
        CpSexprToken token;
        CpKlibStatus status = next(r, &token);
        if (status != CP_KLIB_OK) {
            return status;
        }
        if (token.kind == CP_SEXPR_TOKEN_CLOSE) {
            return CP_KLIB_END;
        }
        if (token.kind != CP_SEXPR_TOKEN_OPEN) {
            continue;
        }
        status = next(r, &token);
        if (status != CP_KLIB_OK) {
            return status;
        }
        if (token.kind != CP_SEXPR_TOKEN_ATOM
            || token.len >= (size_t)KEYWORD_CAP) {
            return CP_KLIB_MALFORMED;
        }
        for (size_t i = 0U; i < token.len; ++i) {
            keyword[i] = r->text[token.start + i];
        }
        keyword[token.len] = '\0';
        return CP_KLIB_OK;
    }
    return CP_KLIB_LIMIT;
}

static CpKlibStatus read_text(CpSexprReader *r, char *out, size_t cap)
{
    CpSexprToken token;
    CpKlibStatus status = next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    CpSexprStatus text = cp_sexpr_token_text(r, &token, out, cap);
    if (text == CP_SEXPR_LIMIT) {
        return CP_KLIB_LIMIT;
    }
    return text == CP_SEXPR_OK ? CP_KLIB_OK : CP_KLIB_MALFORMED;
}

static CpKlibStatus read_length(CpSexprReader *r, int64_t *out)
{
    /* One metre. The limit keeps all products of two lengths in 64 bits. */
    const int64_t limit = 1000000000;
    CpSexprToken token;
    CpKlibStatus status = next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (token.kind != CP_SEXPR_TOKEN_ATOM
        || !cp_json_number_micro(&r->text[token.start], token.len, out)
        || *out > limit || *out < -limit) {
        return CP_KLIB_MALFORMED;
    }
    return CP_KLIB_OK;
}

static CpKlibStatus read_point(CpSexprReader *r, int64_t *x, int64_t *y)
{
    CpKlibStatus status = read_length(r, x);
    return status == CP_KLIB_OK ? read_length(r, y) : status;
}

static CpKlibStatus read_version(CpSexprReader *r, unsigned *out)
{
    CpSexprToken token;
    CpKlibStatus status = next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (token.kind != CP_SEXPR_TOKEN_ATOM || token.len == 0U || token.len > 9U
        || *out != 0U) {
        return CP_KLIB_MALFORMED;
    }
    unsigned value = 0U;
    for (size_t i = 0U; i < token.len; ++i) {
        char c = r->text[token.start + i];
        if (c < '0' || c > '9') {
            return CP_KLIB_MALFORMED;
        }
        value = value * 10U + (unsigned)(c - '0');
    }
    *out = value;
    return CP_KLIB_OK;
}

static CpKlibStatus open_root(CpSexprReader *r, const char *text, size_t len,
                              const char *word)
{
    if (!cp_sexpr_reader_init(r, text, len, (size_t)CP_KLIB_MAX_TOKENS)) {
        return CP_KLIB_MALFORMED;
    }
    CpSexprToken token;
    CpKlibStatus status = next(r, &token);
    if (status != CP_KLIB_OK || token.kind != CP_SEXPR_TOKEN_OPEN) {
        return status == CP_KLIB_OK ? CP_KLIB_MALFORMED : status;
    }
    status = next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    return cp_sexpr_token_is(r, &token, word) ? CP_KLIB_OK : CP_KLIB_FORMAT;
}

/* Only white space can follow the root group. */
static CpKlibStatus close_root(CpSexprReader *r)
{
    CpSexprToken token;
    if (!cp_sexpr_reader_next(r, &token)) {
        return reader_status(r);
    }
    return token.kind == CP_SEXPR_TOKEN_EOF ? CP_KLIB_OK : CP_KLIB_MALFORMED;
}

/* Library table */

static bool row_file(CpKlibRow *row, const char *uri, bool symbols)
{
    const char *prefix = symbols ? "${KICAD10_SYMBOL_DIR}/"
                                 : "${KICAD10_FOOTPRINT_DIR}/";
    const char *suffix = symbols ? ".kicad_sym" : ".pretty";
    size_t at = 0U;
    while (prefix[at] != '\0') {
        if (uri[at] != prefix[at]) {
            return false;
        }
        at++;
    }
    if (!cp_copy(row->file, sizeof row->file, &uri[at])
        || !cp_is_relative_name(row->file)) {
        return false;
    }
    size_t length = 0U;
    for (; row->file[length] != '\0'; ++length) {
        if (row->file[length] == '/') {
            return false;
        }
    }
    size_t tail = 0U;
    while (suffix[tail] != '\0') {
        tail++;
    }
    return (bool)(length > tail && cp_text_is(&row->file[length - tail], suffix));
}

typedef struct {
    char type[32];
    char uri[CP_FOOTPRINT_CAP];
    bool other;
} RowParts;

static CpKlibStatus read_row_field(CpSexprReader *r, const char *keyword,
                                   CpKlibRow *row, RowParts *parts)
{
    if (cp_text_is(keyword, "name")) {
        return read_text(r, row->name, sizeof row->name);
    }
    if (cp_text_is(keyword, "type")) {
        return read_text(r, parts->type, sizeof parts->type);
    }
    if (cp_text_is(keyword, "uri")) {
        return read_text(r, parts->uri, sizeof parts->uri);
    }
    if (!cp_text_is(keyword, "options") && !cp_text_is(keyword, "descr")) {
        parts->other = true;
    }
    return CP_KLIB_OK;
}

static CpKlibStatus read_row(CpSexprReader *r, bool symbols, CpKlibRow *row)
{
    char keyword[KEYWORD_CAP];
    RowParts parts;
    cp_zero_bytes(&parts, sizeof parts);
    cp_zero_bytes(row, sizeof *row);
    unsigned depth = r->depth + 1U;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t step = 0U; step < 32U && status == CP_KLIB_OK; ++step) {
        status = next_child(r, keyword);
        if (status == CP_KLIB_OK) {
            status = read_row_field(r, keyword, row, &parts);
        }
        if (status == CP_KLIB_OK) {
            status = skip_group(r, depth);
        }
    }
    if (status != CP_KLIB_END) {
        return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
    }
    if (row->name[0] == '\0') {
        return CP_KLIB_MALFORMED;
    }
    bool file = row_file(row, parts.uri, symbols);
    row->supported = (bool)(file && cp_text_is(parts.type, "KiCad")
                            && !parts.other);
    return CP_KLIB_OK;
}

size_t cp_klib_table_find(const CpKlibTable *table, const char *name)
{
    if (table == NULL || name == NULL) {
        return CP_KLIB_MAX_ROWS;
    }
    for (size_t i = 0U; i < table->count; ++i) {
        if (cp_text_is(table->rows[i].name, name)) {
            return i;
        }
    }
    return CP_KLIB_MAX_ROWS;
}

static CpKlibStatus add_row(CpSexprReader *r, bool symbols, CpKlibTable *table)
{
    if (table->count >= (size_t)CP_KLIB_MAX_ROWS) {
        return CP_KLIB_LIMIT;
    }
    CpKlibRow *row = &table->rows[table->count];
    CpKlibStatus status = read_row(r, symbols, row);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (cp_klib_table_find(table, row->name) < table->count) {
        return CP_KLIB_MALFORMED;
    }
    table->count++;
    return CP_KLIB_OK;
}

CpKlibStatus cp_klib_table_parse(const char *text, size_t len, bool symbols,
                                 CpKlibTable *table)
{
    if (text == NULL || table == NULL) {
        return CP_KLIB_MALFORMED;
    }
    table->count = 0U;
    CpSexprReader r;
    unsigned version = 0U;
    CpKlibStatus status = open_root(&r, text, len,
        symbols ? "sym_lib_table" : "fp_lib_table");
    while (status == CP_KLIB_OK) {
        char keyword[KEYWORD_CAP];
        status = next_child(&r, keyword);
        if (status != CP_KLIB_OK) {
            break;
        }
        if (cp_text_is(keyword, "lib")) {
            status = add_row(&r, symbols, table);
        } else if (cp_text_is(keyword, "version")) {
            status = read_version(&r, &version);
            status = status == CP_KLIB_OK ? skip_group(&r, 2U) : status;
        } else {
            status = CP_KLIB_FORMAT;
        }
    }
    status = status == CP_KLIB_END ? close_root(&r) : status;
    if (status == CP_KLIB_OK && version != cp_adapter_table_format()) {
        status = CP_KLIB_FORMAT;
    }
    if (status != CP_KLIB_OK) {
        table->count = 0U;
    }
    return status;
}

/* Symbols */

typedef struct {
    CpKlibPin pin;
    char number[CP_KLIB_FILTER_CAP];
} PinParts;

static CpKlibStatus add_pin(CpKlibSymbol *symbol, const CpKlibPin *pin)
{
    if (symbol->pin_count >= (size_t)CP_KLIB_MAX_PINS) {
        return CP_KLIB_LIMIT;
    }
    symbol->pins[symbol->pin_count] = *pin;
    symbol->pin_count++;
    return CP_KLIB_OK;
}

/* Split a pad name such as A12 into the prefix length and the number. */
static bool split_number(const char *text, size_t *prefix, unsigned *value)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    size_t at = length;
    while (at > 0U && text[at - 1U] >= '0' && text[at - 1U] <= '9') {
        at--;
    }
    if (at == length || length - at > 4U) {
        return false;
    }
    unsigned number = 0U;
    for (size_t i = at; i < length; ++i) {
        number = number * 10U + (unsigned)(text[i] - '0');
    }
    *prefix = at;
    *value = number;
    return true;
}

static CpKlibStatus add_range(CpKlibSymbol *symbol, CpKlibPin *pin,
                              const char *first, const char *last)
{
    size_t left = 0U;
    size_t right = 0U;
    unsigned from = 0U;
    unsigned to = 0U;
    if (!split_number(first, &left, &from) || !split_number(last, &right, &to)
        || left != right || from > to || to - from >= CP_KLIB_MAX_STACK) {
        return CP_KLIB_MALFORMED;
    }
    for (size_t i = 0U; i < left; ++i) {
        if (first[i] != last[i]) {
            return CP_KLIB_MALFORMED;
        }
    }
    for (unsigned value = from; value <= to; ++value) {
        CpText text;
        cp_text_init(&text, pin->number, sizeof pin->number);
        for (size_t i = 0U; i < left; ++i) {
            cp_text_char(&text, first[i]);
        }
        cp_text_uint(&text, (unsigned long long)value);
        CpKlibStatus status = text.failed ? CP_KLIB_LIMIT
                                          : add_pin(symbol, pin);
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_OK;
}

/* Add one item of the stacked notation: a number or a range such as 2-5. */
static CpKlibStatus add_item(CpKlibSymbol *symbol, CpKlibPin *pin,
                             const char *item)
{
    char first[CP_PART_NUMBER_CAP * 2] = {0};
    size_t dash = 0U;
    while (item[dash] != '\0' && item[dash] != '-') {
        first[dash] = item[dash];
        dash++;
    }
    if (item[0] == '\0') {
        return CP_KLIB_MALFORMED;
    }
    if (item[dash] == '-') {
        return add_range(symbol, pin, first, &item[dash + 1U]);
    }
    if (!cp_copy(pin->number, sizeof pin->number, item)) {
        return CP_KLIB_LIMIT;
    }
    return add_pin(symbol, pin);
}

static CpKlibStatus add_stack(CpKlibSymbol *symbol, PinParts *parts)
{
    char item[CP_PART_NUMBER_CAP * 2] = {0};
    size_t used = 0U;
    size_t i = 1U;
    CpKlibStatus status = CP_KLIB_OK;
    for (; parts->number[i] != '\0' && parts->number[i] != ']'
           && status == CP_KLIB_OK; ++i) {
        char c = parts->number[i];
        if (c == ',') {
            item[used] = '\0';
            status = add_item(symbol, &parts->pin, item);
            used = 0U;
        } else if (used + 1U >= sizeof item) {
            status = CP_KLIB_LIMIT;
        } else if (c != ' ') {
            item[used] = c;
            used++;
        }
    }
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (parts->number[i] != ']' || parts->number[i + 1U] != '\0') {
        return CP_KLIB_MALFORMED;
    }
    item[used] = '\0';
    return add_item(symbol, &parts->pin, item);
}

static CpKlibStatus read_pin_field(CpSexprReader *r, const char *keyword,
                                   PinParts *parts)
{
    if (cp_text_is(keyword, "at")) {
        return read_point(r, &parts->pin.x, &parts->pin.y);
    }
    if (cp_text_is(keyword, "name")) {
        return read_text(r, parts->pin.name, sizeof parts->pin.name);
    }
    if (cp_text_is(keyword, "number")) {
        return read_text(r, parts->number, sizeof parts->number);
    }
    if (cp_text_is(keyword, "alternate")) {
        parts->pin.alternates = true;
        return CP_KLIB_OK;
    }
    if (cp_text_is(keyword, "hide")) {
        CpSexprToken token;
        CpKlibStatus status = next(r, &token);
        parts->pin.hidden = (bool)(status == CP_KLIB_OK
                                   && cp_sexpr_token_is(r, &token, "yes"));
        return status;
    }
    return CP_KLIB_OK;
}

typedef struct {
    unsigned unit;
    unsigned style;
} UnitName;

static CpKlibStatus read_pin(CpSexprReader *r, const UnitName *place,
                             CpKlibSymbol *symbol)
{
    char keyword[KEYWORD_CAP];
    PinParts parts;
    cp_zero_bytes(&parts, sizeof parts);
    parts.pin.unit = place->unit;
    parts.pin.style = place->style;
    CpSexprToken token;
    CpKlibStatus status = next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (token.kind != CP_SEXPR_TOKEN_ATOM) {
        return CP_KLIB_MALFORMED;
    }
    parts.pin.type = cp_pin_type_parse(&r->text[token.start], token.len);
    if (parts.pin.type == CP_PIN_TYPE_NONE) {
        return CP_KLIB_MALFORMED;
    }
    unsigned depth = r->depth + 1U;
    while (status == CP_KLIB_OK) {
        status = next_child(r, keyword);
        if (status == CP_KLIB_OK) {
            status = read_pin_field(r, keyword, &parts);
        }
        if (status == CP_KLIB_OK) {
            status = skip_group(r, depth);
        }
    }
    if (status != CP_KLIB_END) {
        return status;
    }
    /* KiCad uses the name ~ for a pin without a name. */
    if (cp_text_is(parts.pin.name, "~")) {
        parts.pin.name[0] = '\0';
    }
    if (parts.number[0] == '[') {
        return add_stack(symbol, &parts);
    }
    if (!cp_copy(parts.pin.number, sizeof parts.pin.number, parts.number)) {
        return CP_KLIB_LIMIT;
    }
    return add_pin(symbol, &parts.pin);
}

static bool read_digits(const char *text, size_t *end, unsigned *out)
{
    size_t stop = *end;
    size_t at = stop;
    while (at > 0U && text[at - 1U] >= '0' && text[at - 1U] <= '9') {
        at--;
    }
    if (at == stop || stop - at > 4U || at == 0U || text[at - 1U] != '_') {
        return false;
    }
    unsigned value = 0U;
    for (size_t i = at; i < stop; ++i) {
        value = value * 10U + (unsigned)(text[i] - '0');
    }
    *out = value;
    *end = at - 1U;
    return true;
}

/* A nested symbol has the name BASE_UNIT_STYLE. */
static CpKlibStatus read_unit(CpSexprReader *r, CpKlibSymbol *symbol)
{
    char keyword[KEYWORD_CAP];
    char name[CP_LIB_ID_CAP + 16] = {0};
    CpKlibStatus status = read_text(r, name, sizeof name);
    if (status != CP_KLIB_OK) {
        return status;
    }
    size_t end = 0U;
    while (name[end] != '\0') {
        end++;
    }
    UnitName place = {0U, 0U};
    if (!read_digits(name, &end, &place.style)
        || !read_digits(name, &end, &place.unit)) {
        return CP_KLIB_MALFORMED;
    }
    if (place.style > (unsigned)CP_KLIB_MAX_STYLES) {
        return CP_KLIB_LIMIT;
    }
    symbol->unit_count = place.unit > symbol->unit_count ? place.unit
                                                         : symbol->unit_count;
    symbol->style_count = place.style > symbol->style_count
        ? place.style : symbol->style_count;
    unsigned depth = r->depth + 1U;
    while (status == CP_KLIB_OK) {
        status = next_child(r, keyword);
        if (status != CP_KLIB_OK) {
            break;
        }
        status = cp_text_is(keyword, "pin") ? read_pin(r, &place, symbol)
                                            : skip_group(r, depth);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static CpKlibStatus read_property(CpSexprReader *r, CpKlibSymbol *symbol)
{
    CpSexprToken token;
    char name[CP_NAME_CAP];
    CpKlibStatus status = next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    /* KiCad writes (property private "NAME" "VALUE") for a private field. */
    if (cp_sexpr_token_is(r, &token, "private")) {
        status = next(r, &token);
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    CpSexprStatus text = cp_sexpr_token_text(r, &token, name, sizeof name);
    if (text == CP_SEXPR_FIELD) {
        return CP_KLIB_MALFORMED;
    }
    if (cp_text_is(name, "Footprint")) {
        return read_text(r, symbol->footprint, sizeof symbol->footprint);
    }
    if (cp_text_is(name, "ki_fp_filters")) {
        return read_text(r, symbol->filters, sizeof symbol->filters);
    }
    return CP_KLIB_OK;
}

/* The reader is after the word symbol. */
static CpKlibStatus read_symbol(CpSexprReader *r, CpKlibSymbol *symbol)
{
    char keyword[KEYWORD_CAP];
    symbol->extends[0] = '\0';
    symbol->footprint[0] = '\0';
    symbol->filters[0] = '\0';
    symbol->power = false;
    symbol->unit_count = 0U;
    symbol->style_count = 0U;
    symbol->pin_count = 0U;
    unsigned depth = r->depth + 1U;
    CpKlibStatus status = read_text(r, symbol->name, sizeof symbol->name);
    while (status == CP_KLIB_OK) {
        status = next_child(r, keyword);
        if (status != CP_KLIB_OK) {
            break;
        }
        if (cp_text_is(keyword, "symbol")) {
            status = read_unit(r, symbol);
            continue;
        }
        if (cp_text_is(keyword, "extends")) {
            status = read_text(r, symbol->extends, sizeof symbol->extends);
        } else if (cp_text_is(keyword, "property")) {
            status = read_property(r, symbol);
        } else if (cp_text_is(keyword, "power")) {
            symbol->power = true;
        }
        status = status == CP_KLIB_OK ? skip_group(r, depth) : status;
    }
    if (status != CP_KLIB_END) {
        return status;
    }
    symbol->end = r->pos;
    return symbol->name[0] == '\0' ? CP_KLIB_MALFORMED : CP_KLIB_OK;
}

CpKlibStatus cp_klib_reader_init(CpKlibReader *reader, const char *text,
                                 size_t len)
{
    if (reader == NULL || text == NULL) {
        return CP_KLIB_MALFORMED;
    }
    reader->version = 0U;
    return open_root(&reader->reader, text, len, "kicad_symbol_lib");
}

/* The end of the library must have the supported format. */
static CpKlibStatus end_library(CpKlibReader *reader)
{
    CpKlibStatus status = close_root(&reader->reader);
    if (status != CP_KLIB_OK) {
        return status;
    }
    return reader->version == cp_adapter_symbol_format() ? CP_KLIB_END
                                                         : CP_KLIB_FORMAT;
}

static CpKlibStatus start_symbol(CpKlibReader *reader, CpKlibSymbol *symbol)
{
    if (reader->version != cp_adapter_symbol_format()) {
        return CP_KLIB_FORMAT;
    }
    /* The group starts at the parenthesis before the keyword. */
    size_t start = reader->reader.pos;
    while (start > 0U && reader->reader.text[start] != '(') {
        start--;
    }
    symbol->start = start;
    return read_symbol(&reader->reader, symbol);
}

CpKlibStatus cp_klib_reader_next(CpKlibReader *reader, CpKlibSymbol *symbol)
{
    if (reader == NULL || symbol == NULL) {
        return CP_KLIB_MALFORMED;
    }
    CpSexprReader *r = &reader->reader;
    for (size_t step = 0U; step < 64U; ++step) {
        char keyword[KEYWORD_CAP];
        CpKlibStatus status = next_child(r, keyword);
        if (status == CP_KLIB_END) {
            return end_library(reader);
        }
        if (status != CP_KLIB_OK) {
            return status;
        }
        if (cp_text_is(keyword, "symbol")) {
            return start_symbol(reader, symbol);
        }
        if (cp_text_is(keyword, "version")) {
            status = read_version(r, &reader->version);
        }
        status = status == CP_KLIB_OK ? skip_group(r, 2U) : status;
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_LIMIT;
}

CpKlibStatus cp_klib_symbol_at(const char *text, size_t len, size_t start,
                               CpKlibSymbol *symbol)
{
    if (text == NULL || symbol == NULL || start >= len) {
        return CP_KLIB_MALFORMED;
    }
    CpSexprReader r;
    CpKlibStatus status = open_root(&r, &text[start], len - start, "symbol");
    if (status != CP_KLIB_OK) {
        return status;
    }
    status = read_symbol(&r, symbol);
    symbol->start = start;
    symbol->end += start;
    return status;
}

/* Footprints */

typedef struct {
    bool used;
    int64_t left;
    int64_t top;
    int64_t right;
    int64_t bottom;
} Box;

static void box_add(Box *box, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!box->used) {
        box->used = true;
        box->left = x;
        box->right = x;
        box->top = y;
        box->bottom = y;
        return;
    }
    box->left = x < box->left ? x : box->left;
    box->right = x > box->right ? x : box->right;
    box->top = y < box->top ? y : box->top;
    box->bottom = y > box->bottom ? y : box->bottom;
}

static CpKlibStatus read_corner(CpSexprReader *r, Box *box)
{
    int64_t x = 0;
    int64_t y = 0;
    CpKlibStatus status = read_point(r, &x, &y);
    if (status == CP_KLIB_OK) {
        box_add(box, x, y);
    }
    return status;
}

static CpKlibStatus read_points(CpSexprReader *r, Box *box)
{
    char keyword[KEYWORD_CAP];
    unsigned depth = r->depth + 1U;
    CpKlibStatus status = CP_KLIB_OK;
    while (status == CP_KLIB_OK) {
        status = next_child(r, keyword);
        if (status == CP_KLIB_OK && cp_text_is(keyword, "xy")) {
            status = read_corner(r, box);
        }
        if (status == CP_KLIB_OK) {
            status = skip_group(r, depth);
        }
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

typedef struct {
    Box box;
    bool fab;
    bool circle;
    int64_t x;
    int64_t y;
} Shape;

static int64_t distance(int64_t dx, int64_t dy)
{
    int64_t square = dx * dx + dy * dy;
    int64_t low = 0;
    int64_t high = 3000000000;
    for (unsigned step = 0U; step < 40U && low < high; ++step) {
        int64_t middle = low + (high - low + 1) / 2;
        if (middle * middle <= square) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    return low;
}

static CpKlibStatus read_shape_field(CpSexprReader *r, const char *keyword,
                                     Shape *shape)
{
    int64_t x = 0;
    int64_t y = 0;
    if (cp_text_is(keyword, "layer")) {
        char layer[CP_NAME_CAP];
        CpKlibStatus status = read_text(r, layer, sizeof layer);
        shape->fab = (bool)(status == CP_KLIB_OK && cp_text_is(layer, "F.Fab"));
        return status;
    }
    if (cp_text_is(keyword, "center")) {
        shape->circle = true;
        return read_point(r, &shape->x, &shape->y);
    }
    if (!cp_text_is(keyword, "start") && !cp_text_is(keyword, "mid")
        && !cp_text_is(keyword, "end")) {
        return CP_KLIB_OK;
    }
    CpKlibStatus status = read_point(r, &x, &y);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (shape->circle) {
        int64_t radius = distance(x - shape->x, y - shape->y);
        box_add(&shape->box, shape->x - radius, shape->y - radius);
        box_add(&shape->box, shape->x + radius, shape->y + radius);
        return CP_KLIB_OK;
    }
    box_add(&shape->box, x, y);
    return CP_KLIB_OK;
}

static CpKlibStatus read_shape(CpSexprReader *r, Box *outline)
{
    char keyword[KEYWORD_CAP];
    Shape shape;
    cp_zero_bytes(&shape, sizeof shape);
    unsigned depth = r->depth + 1U;
    CpKlibStatus status = CP_KLIB_OK;
    while (status == CP_KLIB_OK) {
        status = next_child(r, keyword);
        if (status != CP_KLIB_OK) {
            break;
        }
        if (cp_text_is(keyword, "pts")) {
            status = read_points(r, &shape.box);
            continue;
        }
        status = read_shape_field(r, keyword, &shape);
        status = status == CP_KLIB_OK ? skip_group(r, depth) : status;
    }
    if (status != CP_KLIB_END) {
        return status;
    }
    if (shape.fab && shape.box.used) {
        box_add(outline, shape.box.left, shape.box.top);
        box_add(outline, shape.box.right, shape.box.bottom);
    }
    return CP_KLIB_OK;
}

/* True in copper when one of the layers is a copper layer. */
static CpKlibStatus read_layers(CpSexprReader *r, bool *copper)
{
    unsigned depth = r->depth;
    CpKlibStatus status = CP_KLIB_OK;
    *copper = false;
    for (size_t step = 0U; step < (size_t)CP_KLIB_MAX_STACK; ++step) {
        CpSexprToken token;
        status = next(r, &token);
        if (status != CP_KLIB_OK || r->depth < depth) {
            return status;
        }
        char layer[CP_NAME_CAP];
        CpSexprStatus text = cp_sexpr_token_text(r, &token, layer,
                                                 sizeof layer);
        size_t length = 0U;
        while (text == CP_SEXPR_OK && layer[length] != '\0') {
            length++;
        }
        if (length > 3U && cp_text_is(&layer[length - 3U], ".Cu")) {
            *copper = true;
        }
    }
    return CP_KLIB_LIMIT;
}

typedef struct {
    CpKlibPad pad;
    bool copper;
} PadParts;

static CpKlibStatus read_pad_field(CpSexprReader *r, const char *keyword,
                                   PadParts *parts)
{
    CpKlibPad *pad = &parts->pad;
    if (cp_text_is(keyword, "layers")) {
        return read_layers(r, &parts->copper);
    }
    if (cp_text_is(keyword, "at")) {
        return read_point(r, &pad->x, &pad->y);
    }
    if (cp_text_is(keyword, "size")) {
        return read_point(r, &pad->width, &pad->height);
    }
    if (!cp_text_is(keyword, "property")) {
        return CP_KLIB_OK;
    }
    CpSexprToken token;
    CpKlibStatus status = next(r, &token);
    if (status == CP_KLIB_OK
        && cp_sexpr_token_is(r, &token, "pad_prop_heatsink")) {
        pad->heatsink = true;
    }
    return status;
}

static CpKlibStatus keep_pad(CpKlibFootprint *footprint, const CpKlibPad *pad)
{
    bool numbered = (bool)(pad->number[0] != '\0');
    CpKlibPad *list = numbered ? footprint->pads : footprint->unnumbered;
    size_t *count = numbered ? &footprint->pad_count
                             : &footprint->unnumbered_count;
    if (*count >= (size_t)CP_KLIB_MAX_PADS) {
        return CP_KLIB_LIMIT;
    }
    list[*count] = *pad;
    (*count)++;
    return CP_KLIB_OK;
}

static CpKlibStatus read_pad(CpSexprReader *r, CpKlibFootprint *footprint)
{
    char keyword[KEYWORD_CAP];
    PadParts parts;
    cp_zero_bytes(&parts, sizeof parts);
    CpKlibPad *pad = &parts.pad;
    CpKlibStatus status = read_text(r, pad->number, sizeof pad->number);
    CpSexprToken token;
    if (status == CP_KLIB_OK) {
        status = next(r, &token);
    }
    if (status != CP_KLIB_OK) {
        return status;
    }
    bool plated = (bool)(!cp_sexpr_token_is(r, &token, "np_thru_hole"));
    pad->through = cp_sexpr_token_is(r, &token, "thru_hole");
    unsigned depth = r->depth + 1U;
    while (status == CP_KLIB_OK) {
        status = next_child(r, keyword);
        if (status == CP_KLIB_OK) {
            status = read_pad_field(r, keyword, &parts);
        }
        if (status == CP_KLIB_OK) {
            status = skip_group(r, depth);
        }
    }
    if (status != CP_KLIB_END) {
        return status;
    }
    if (!plated || !parts.copper) {
        return CP_KLIB_OK;
    }
    return keep_pad(footprint, pad);
}

static bool is_shape(const char *keyword)
{
    return (bool)(cp_text_is(keyword, "fp_line") || cp_text_is(keyword, "fp_rect")
                  || cp_text_is(keyword, "fp_poly")
                  || cp_text_is(keyword, "fp_circle")
                  || cp_text_is(keyword, "fp_arc"));
}

static CpKlibStatus read_footprint_child(CpSexprReader *r, const char *keyword,
                                         CpKlibFootprint *footprint,
                                         Box *outline)
{
    if (cp_text_is(keyword, "pad")) {
        return read_pad(r, footprint);
    }
    if (is_shape(keyword)) {
        return read_shape(r, outline);
    }
    CpKlibStatus status = CP_KLIB_OK;
    if (cp_text_is(keyword, "version")) {
        status = read_version(r, &footprint->version);
    }
    return status == CP_KLIB_OK ? skip_group(r, 2U) : status;
}

CpKlibStatus cp_klib_footprint_parse(const char *text, size_t len,
                                     CpKlibFootprint *footprint)
{
    if (text == NULL || footprint == NULL) {
        return CP_KLIB_MALFORMED;
    }
    footprint->version = 0U;
    footprint->pad_count = 0U;
    footprint->unnumbered_count = 0U;
    footprint->name[0] = '\0';
    Box outline;
    cp_zero_bytes(&outline, sizeof outline);
    CpSexprReader r;
    CpKlibStatus status = open_root(&r, text, len, "footprint");
    if (status == CP_KLIB_OK) {
        status = read_text(&r, footprint->name, sizeof footprint->name);
    }
    while (status == CP_KLIB_OK) {
        char keyword[KEYWORD_CAP];
        status = next_child(&r, keyword);
        if (status == CP_KLIB_OK) {
            status = read_footprint_child(&r, keyword, footprint, &outline);
        }
    }
    status = status == CP_KLIB_END ? close_root(&r) : status;
    if (status == CP_KLIB_OK
        && footprint->version != cp_adapter_footprint_format()) {
        status = CP_KLIB_FORMAT;
    }
    footprint->has_outline = outline.used;
    footprint->left = outline.left;
    footprint->top = outline.top;
    footprint->right = outline.right;
    footprint->bottom = outline.bottom;
    if (status != CP_KLIB_OK) {
        footprint->pad_count = 0U;
        footprint->unnumbered_count = 0U;
    }
    return status;
}
