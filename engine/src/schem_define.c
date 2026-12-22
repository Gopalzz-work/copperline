#include "schem_symbol.h"
#include "inspect.h"
#include "sexpr_walk.h"
#include "text.h"

/* Definitions of symbols: find one in a library, make a derived symbol flat and
 * write it for lib_symbols. The library text can be damaged. */

enum {
    MAX_CHILDREN = 8192,
    SYMBOL_TOKENS = 1048576,
    MARGIN = 2540000
};

static const uint64_t hash_start = 14695981039346656037ULL;

typedef struct {
    CpSchematic *design;
    CpSchemPart *part;
    CpPartWork *work;
    size_t length;
    size_t chain[CP_KLIB_MAX_ALIAS_DEPTH + 1];
    size_t depth;
    CpSchemError *error;
    CpText out;
    bool indent;
} Define;

void cp_symbol_put_string(CpText *out, const char *value)
{
    cp_text_char(out, '"');
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        if (value[i] == '\n') {
            cp_text_add(out, "\\n");
            continue;
        }
        if (value[i] == '"' || value[i] == '\\') {
            cp_text_char(out, '\\');
        }
        cp_text_char(out, value[i]);
    }
    cp_text_char(out, '"');
}

void cp_schem_put_net_name(CpText *out, const char *name)
{
    char text[CP_NAME_CAP * 8];
    CpText writer;
    cp_text_init(&writer, text, sizeof text);
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (name[i] == '/') {
            cp_text_add(&writer, "{slash}");
        } else {
            cp_text_char(&writer, name[i]);
        }
    }
    cp_symbol_put_string(out, text);
    out->failed = (bool)(out->failed || writer.failed);
}

void cp_symbol_put_length(CpText *out, int64_t value)
{
    uint64_t size = value < 0 ? (uint64_t)-value : (uint64_t)value;
    if (value < 0) {
        cp_text_char(out, '-');
    }
    cp_text_uint(out, size / 1000000ULL);
    uint64_t rest = size % 1000000ULL;
    if (rest == 0ULL) {
        return;
    }
    cp_text_char(out, '.');
    for (uint64_t scale = 100000ULL; scale > 0ULL && rest > 0ULL;
         scale /= 10ULL) {
        cp_text_char(out, (char)('0' + (char)(rest / scale)));
        rest %= scale;
    }
}

void cp_symbol_hash(const char *text, size_t length, char out[32])
{
    uint64_t hash = hash_start;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    (void)cp_hash_format(out, hash);
}

bool cp_symbol_token_hash(const char *text, size_t length, char out[32])
{
    CpSexprReader r;
    uint64_t hash = hash_start;
    if (!cp_sexpr_reader_init(&r, text, length, (size_t)SYMBOL_TOKENS)) {
        return false;
    }
    for (size_t step = 0U; step < (size_t)SYMBOL_TOKENS; ++step) {
        CpSexprToken token;
        if (!cp_sexpr_reader_next(&r, &token)) {
            return false;
        }
        if (token.kind == CP_SEXPR_TOKEN_EOF) {
            return (bool)(r.depth == 0U && cp_hash_format(out, hash));
        }
        const unsigned char kind = (unsigned char)token.kind;
        cp_hash_fnv1a_update(&hash, &kind, 1U);
        cp_hash_fnv1a_update(&hash, (const unsigned char *)&text[token.start],
                             token.len);
    }
    return false;
}

static bool unsupported(const Define *d, const char *message)
{
    return cp_schem_refuse(d->error, "unsupported_symbol",
                           d->part->library_id, message);
}

/* Library index */

static size_t find_entry(const CpPartWork *work, const char *name)
{
    size_t at = 0U;
    while (at < work->entry_count
           && !cp_text_is(work->entries[at].name, name)) {
        at++;
    }
    return at;
}

static bool add_entry(const Define *d)
{
    CpPartWork *work = d->work;
    CpPartEntry *entry = &work->entries[work->entry_count];
    if (find_entry(work, work->symbol.name) < work->entry_count) {
        return unsupported(d, "The library defines a symbol name more than one time.");
    }
    (void)cp_copy(entry->name, sizeof entry->name, work->symbol.name);
    (void)cp_copy(entry->extends, sizeof entry->extends, work->symbol.extends);
    entry->start = work->symbol.start;
    entry->end = work->symbol.end;
    work->entry_count++;
    return true;
}

static bool index_library(const Define *d)
{
    CpPartWork *work = d->work;
    work->entry_count = 0U;
    CpKlibStatus status = cp_klib_reader_init(&work->reader, work->text,
                                              d->length);
    while (status == CP_KLIB_OK
           && work->entry_count < (size_t)CP_KLIB_MAX_SYMBOLS) {
        status = cp_klib_reader_next(&work->reader, &work->symbol);
        if (status == CP_KLIB_OK && !add_entry(d)) {
            return false;
        }
    }
    return status == CP_KLIB_END ? true
        : unsupported(d, "The symbol library cannot be read completely.");
}

/* The chain has the symbol first and its base last. */
static bool find_chain(Define *d, const char *name)
{
    uint64_t hash = hash_start;
    size_t at = find_entry(d->work, name);
    for (d->depth = 0U; d->depth <= (size_t)CP_KLIB_MAX_ALIAS_DEPTH;) {
        if (at >= d->work->entry_count) {
            break;
        }
        const CpPartEntry *entry = &d->work->entries[at];
        cp_hash_fnv1a_update(&hash,
            (const unsigned char *)&d->work->text[entry->start],
            entry->end - entry->start);
        d->chain[d->depth] = at;
        d->depth++;
        if (entry->extends[0] == '\0') {
            return cp_hash_format(d->part->definition_hash, hash);
        }
        at = find_entry(d->work, entry->extends);
    }
    return unsupported(d, "The library does not have this symbol or its base symbol.");
}

/* Children of one definition */

/* start and end are offsets in the library text. empty is true for a property
 * with an empty value. */
typedef struct {
    char word[CP_WALK_WORD_CAP];
    char name[CP_LIB_ID_CAP + 16];
    size_t start;
    size_t end;
    size_t name_end;
    bool empty;
} Child;

typedef struct {
    CpSexprReader reader;
    const char *text;
    size_t base;
} Children;

static bool open_children(const Define *d, size_t link, Children *c)
{
    const CpPartEntry *entry = &d->work->entries[d->chain[link]];
    char name[CP_LIB_ID_CAP];
    c->base = entry->start;
    c->text = &d->work->text[entry->start];
    return (bool)(cp_walk_open(&c->reader, c->text, entry->end - entry->start,
                               "symbol") == CP_KLIB_OK
                  && cp_walk_text(&c->reader, name, sizeof name) == CP_KLIB_OK);
}

/* Read the name and the value state of a property. A private property has one
 * more word. */
static CpKlibStatus read_name(CpSexprReader *r, Child *child)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(r, &token);
    if (status == CP_KLIB_OK && cp_sexpr_token_is(r, &token, "private")) {
        status = cp_walk_next(r, &token);
    }
    if (status != CP_KLIB_OK
        || cp_sexpr_token_text(r, &token, child->name, sizeof child->name)
            != CP_SEXPR_OK) {
        return CP_KLIB_MALFORMED;
    }
    child->name_end = r->pos;
    if (!cp_text_is(child->word, "property")) {
        return CP_KLIB_OK;
    }
    status = cp_walk_next(r, &token);
    child->empty = (bool)(status == CP_KLIB_OK
                          && token.kind == CP_SEXPR_TOKEN_STRING
                          && token.len <= 2U);
    return status;
}

/* CP_KLIB_END is the end of the definition. */
static CpKlibStatus next_child(Children *c, Child *child)
{
    CpSexprReader *r = &c->reader;
    size_t before = r->pos;
    cp_zero_bytes(child, sizeof *child);
    CpKlibStatus status = cp_walk_child(r, child->word);
    if (status != CP_KLIB_OK) {
        return status;
    }
    size_t start = before;
    while (start < r->pos && c->text[start] != '(') {
        if (c->text[start] != ' ' && c->text[start] != '\t'
            && c->text[start] != '\n' && c->text[start] != '\r') {
            return CP_KLIB_MALFORMED;
        }
        start++;
    }
    if (cp_text_is(child->word, "property")
        || cp_text_is(child->word, "symbol")) {
        status = read_name(r, child);
    }
    status = status == CP_KLIB_OK ? cp_walk_skip(r, 2U) : status;
    child->start = c->base + start;
    child->end = c->base + r->pos;
    child->name_end += c->base;
    return status;
}

/* Output */

/* Copy with one more level of indentation for a sheet. A carriage return outside a string
 * is dropped, so that the file has one kind of line end. */
static void copy_text(Define *d, size_t start, size_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool string = false;
    for (size_t i = start; i < end; ++i) {
        char c = d->work->text[i];
        if (string && c == '\\' && i + 1U < end) {
            cp_text_char(&d->out, c);
            i++;
            cp_text_char(&d->out, d->work->text[i]);
            continue;
        }
        string = (bool)(c == '"' ? !string : string);
        if (string || c != '\r') {
            cp_text_char(&d->out, c);
        }
        if (d->indent && !string && c == '\n') {
            cp_text_char(&d->out, '\t');
        }
    }
}

static bool inherits(const char *name)
{
    static const char *const names[] = {"Reference", "Value", "Footprint",
        "Datasheet", "Description", "ki_keywords", "ki_fp_filters"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(name, names[i])) {
            return true;
        }
    }
    return false;
}

typedef struct {
    size_t first;
    size_t end;
    bool any;
} Links;

/* Find the property in one link. An empty value of a standard field takes the
 * value of the base, so only any finds it. */
static bool find_in_link(const Define *d, size_t link, bool any,
                         const char *name, Child *out)
{
    Children c;
    CpKlibStatus status = open_children(d, link, &c) ? CP_KLIB_OK
                                                     : CP_KLIB_MALFORMED;
    for (size_t i = 0U; i < (size_t)MAX_CHILDREN && status == CP_KLIB_OK;
         ++i) {
        status = next_child(&c, out);
        if (status == CP_KLIB_OK && cp_text_is(out->word, "property")
            && cp_text_is(out->name, name)
            && (any || !out->empty || !inherits(name))) {
            return true;
        }
    }
    return false;
}

static bool find_property(const Define *d, Links links, const char *name,
                          Child *out)
{
    for (size_t link = links.first; link < links.end; ++link) {
        if (find_in_link(d, link, links.any, name, out)) {
            return true;
        }
    }
    return false;
}

static void put_break(Define *d)
{
    cp_text_add(&d->out, "\n\t\t\t");
}

/* A property that no lower link has is new in this link. The text is that of
 * the last link that states it. */
static void put_if_new(Define *d, size_t link, const Child *child)
{
    const Links lower = {link, d->depth, true};
    const Links upper = {0U, link, false};
    Child other;
    if (!cp_text_is(child->word, "property")
        || find_property(d, lower, child->name, &other)) {
        return;
    }
    const Child *item = find_property(d, upper, child->name, &other)
        ? &other : child;
    put_break(d);
    copy_text(d, item->start, item->end);
}

static bool put_new_properties(Define *d)
{
    for (size_t link = d->depth - 1U; link > 0U; --link) {
        Children c;
        Child child;
        CpKlibStatus status = open_children(d, link - 1U, &c)
            ? next_child(&c, &child) : CP_KLIB_MALFORMED;
        for (size_t i = 0U; i < (size_t)MAX_CHILDREN
                            && status == CP_KLIB_OK; ++i) {
            put_if_new(d, link, &child);
            status = next_child(&c, &child);
        }
        if (status != CP_KLIB_END) {
            return false;
        }
    }
    return true;
}

/* A unit has the name BASE_UNIT_STYLE. A derived symbol gives its own name. */
static bool put_unit(Define *d, const Child *unit, const char *base, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *name)
{
    size_t length = 0U;
    while (base[length] != '\0' && unit->name[length] == base[length]) {
        length++;
    }
    if (base[length] != '\0' || unit->name[length] != '_') {
        return false;
    }
    char full[CP_LIB_ID_CAP + 16];
    CpText text;
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, name);
    cp_text_add(&text, &unit->name[length]);
    put_break(d);
    cp_text_add(&d->out, "(symbol ");
    cp_symbol_put_string(&d->out, full);
    copy_text(d, unit->name_end, unit->end);
    return (bool)!text.failed;
}

static bool put_child(Define *d, const Child *child, const char *base,
                      const char *name)
{
    if (cp_text_is(child->word, "symbol")) {
        return put_unit(d, child, base, name);
    }
    Child item = *child;
    if (cp_text_is(child->word, "property")) {
        const Links upper = {0U, d->depth - 1U, false};
        Child other;
        if (find_property(d, upper, child->name, &other)) {
            item = other;
        }
    }
    put_break(d);
    copy_text(d, item.start, item.end);
    return true;
}

/* Write the base with the name of the symbol and the fields of each link. The
 * new fields are before the first unit. */
static bool put_definition(Define *d, const char *name)
{
    const char *base = d->work->entries[d->chain[d->depth - 1U]].name;
    Children c;
    Child child;
    bool fields = false;
    cp_text_add(&d->out, "(symbol ");
    cp_symbol_put_string(&d->out, d->part->library_id);
    if (!open_children(d, d->depth - 1U, &c)) {
        return false;
    }
    CpKlibStatus status = next_child(&c, &child);
    for (size_t i = 0U; i < (size_t)MAX_CHILDREN && status == CP_KLIB_OK; ++i) {
        bool first = (bool)(!fields && cp_text_is(child.word, "symbol"));
        fields = (bool)(fields || first);
        if ((first && !put_new_properties(d))
            || !put_child(d, &child, base, name)) {
            return false;
        }
        status = next_child(&c, &child);
    }
    cp_text_add(&d->out, "\n\t\t)");
    return (bool)(status == CP_KLIB_END && (fields || d->depth == 1U));
}

/* Box of the graphics and the pins. y points down as in a sheet. */

typedef struct {
    CpSchemBox box;
    bool used;
    int64_t center_x;
    int64_t center_y;
} Extent;

static void extend(Extent *e, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!e->used) {
        const CpSchemBox box = {x, -y, x, -y};
        e->box = box;
        e->used = true;
    }
    e->box.left = x < e->box.left ? x : e->box.left;
    e->box.right = x > e->box.right ? x : e->box.right;
    e->box.top = -y < e->box.top ? -y : e->box.top;
    e->box.bottom = -y > e->box.bottom ? -y : e->box.bottom;
}

static bool point_word(const char *word)
{
    static const char *const words[] = {"xy", "start", "mid", "end", "at",
                                        "center"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_text_is(word, words[i])) {
            return true;
        }
    }
    return false;
}

static CpKlibStatus measure_group(CpSexprReader *r, const char *word, Extent *e)
{
    if (cp_text_is(word, "property")) {
        return cp_walk_skip(r, r->depth);
    }
    if (point_word(word)) {
        CpKlibStatus status = cp_walk_point(r, &e->center_x, &e->center_y);
        if (status == CP_KLIB_OK) {
            extend(e, e->center_x, e->center_y);
        }
        return status;
    }
    if (!cp_text_is(word, "radius")) {
        return CP_KLIB_OK;
    }
    int64_t radius = 0;
    CpKlibStatus status = cp_walk_length(r, &radius);
    extend(e, e->center_x - radius, e->center_y - radius);
    extend(e, e->center_x + radius, e->center_y + radius);
    return status;
}

/* An arc can go a small distance past its points. The margin includes it. */
static bool measure(const char *text, size_t length, CpSchemBox *box)
{
    CpSexprReader r;
    Extent e;
    cp_zero_bytes(&e, sizeof e);
    CpKlibStatus status = cp_walk_open(&r, text, length, "symbol");
    for (size_t i = 0U; i < (size_t)SYMBOL_TOKENS && status == CP_KLIB_OK
                        && r.depth > 0U; ++i) {
        CpSexprToken token;
        status = cp_walk_next(&r, &token);
        if (status != CP_KLIB_OK || token.kind != CP_SEXPR_TOKEN_OPEN) {
            continue;
        }
        char word[CP_WALK_WORD_CAP] = {0};
        status = cp_walk_next(&r, &token);
        for (size_t k = 0U; k < token.len && k + 1U < sizeof word; ++k) {
            word[k] = text[token.start + k];
        }
        status = status == CP_KLIB_OK ? measure_group(&r, word, &e) : status;
    }
    e.box.left -= MARGIN;
    e.box.top -= MARGIN;
    e.box.right += MARGIN;
    e.box.bottom += MARGIN;
    *box = e.box;
    return (bool)(status == CP_KLIB_OK && r.depth == 0U);
}

/* Pins of the first body style. */
static bool take_pins(const Define *d)
{
    CpSchematic *design = d->design;
    const CpKlibSymbol *symbol = &d->work->symbol;
    d->part->symbol_pin_start = design->symbol_pin_count;
    d->part->symbol_pin_count = 0U;
    d->part->unit_count = symbol->unit_count == 0U ? 1U : symbol->unit_count;
    for (size_t i = 0U; i < symbol->pin_count; ++i) {
        const CpKlibPin *pin = &symbol->pins[i];
        if (pin->style > 1U) {
            continue;
        }
        if (design->symbol_pin_count >= (size_t)CP_SCHEM_MAX_SYMBOL_PINS) {
            return cp_schem_limit(d->error, d->part->library_id);
        }
        if (pin->angle == (unsigned)CP_KLIB_BAD_ANGLE) {
            return unsupported(d, "A pin has an angle that KiCad does not use.");
        }
        CpSchemSymbolPin *out = &design->symbol_pins[design->symbol_pin_count];
        cp_zero_bytes(out, sizeof *out);
        (void)cp_copy(out->number, sizeof out->number, pin->number);
        (void)cp_copy(out->name, sizeof out->name, pin->name);
        out->type = pin->type;
        out->unit = pin->unit;
        out->angle = pin->angle;
        out->hidden = pin->hidden;
        out->alternates = pin->alternates;
        out->x = pin->x;
        out->y = pin->y;
        design->symbol_pin_count++;
        d->part->symbol_pin_count++;
    }
    return true;
}

static bool start_definition(Define *d)
{
    size_t used = d->design->definition_used;
    if (used + 1U >= (size_t)CP_SCHEM_DEFINITION_CAP) {
        return cp_schem_limit(d->error, d->part->library_id);
    }
    cp_text_init(&d->out, &d->design->definitions[used],
                 (size_t)CP_SCHEM_DEFINITION_CAP - used);
    return true;
}

bool cp_symbol_embed(CpSchematic *design, size_t index, const char *name,
                     size_t length, CpPartWork *work, CpSchemError *error)
{
    if (design == NULL || name == NULL || work == NULL || error == NULL
        || index > (size_t)CP_PLAN_MAX_PARTS) {
        return false;
    }
    Define d;
    cp_zero_bytes(&d, sizeof d);
    d.design = design;
    d.part = &design->parts[index];
    d.work = work;
    d.length = length;
    d.error = error;
    d.indent = true;
    if (!index_library(&d) || !find_chain(&d, name) || !start_definition(&d)) {
        return false;
    }
    if (!put_definition(&d, name)) {
        return d.out.failed ? cp_schem_limit(error, d.part->library_id)
            : unsupported(&d, "The definition has a form that Copperline cannot copy completely.");
    }
    const char *text = d.out.data;
    if (d.out.failed) {
        return cp_schem_limit(error, d.part->library_id);
    }
    d.part->embedded.start = design->definition_used;
    d.part->embedded.length = d.out.len;
    design->definition_used += d.out.len + 1U;
    if (cp_klib_symbol_at(text, d.out.len, 0U, &work->symbol) != CP_KLIB_OK
        || !measure(text, d.out.len, &d.part->box)) {
        return unsupported(&d, "The definition cannot be read again.");
    }
    return take_pins(&d);
}

/* Installed library */

static bool split_id(const char *id, char library[CP_NAME_CAP],
                     char name[CP_LIB_ID_CAP])
{
    CpText left;
    CpText right;
    cp_text_init(&left, library, CP_NAME_CAP);
    cp_text_init(&right, name, CP_LIB_ID_CAP);
    size_t at = 0U;
    for (; id[at] != '\0' && id[at] != ':'; ++at) {
        cp_text_char(&left, id[at]);
    }
    if (id[at] != ':') {
        return false;
    }
    cp_text_add(&right, &id[at + 1U]);
    return (bool)(!left.failed && !right.failed && name[0] != '\0');
}

static bool read_library(const char *share, const char *library, // NOLINT(bugprone-easily-swappable-parameters)
                         CpPartWork *work, size_t *length)
{
    char table[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    char folder[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    if (!cp_adapter_symbol_paths(share, table, sample)
        || cp_project_read_bounded(NULL, table, work->text,
                                   (size_t)CP_MAX_TABLE_BYTES, length)
            != CP_READ_OK
        || cp_klib_table_parse(work->text, *length, true, &work->table)
            != CP_KLIB_OK) {
        return false;
    }
    size_t row = cp_klib_table_find(&work->table, library);
    return (bool)(row < work->table.count && work->table.rows[row].supported
        && cp_path_join(folder, share, "symbols")
        && cp_path_join(path, folder, work->table.rows[row].file)
        && cp_project_read_bounded(NULL, path, work->text,
                                   (size_t)CP_KLIB_MAX_BYTES, length)
            == CP_READ_OK);
}

bool cp_symbol_nickname_free(const char *share, CpPartWork *work)
{
    char table[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    size_t length = 0U;
    return (bool)(share != NULL && work != NULL
        && cp_adapter_symbol_paths(share, table, sample)
        && cp_project_read_bounded(NULL, table, work->text,
                                   (size_t)CP_MAX_TABLE_BYTES, &length)
            == CP_READ_OK
        && cp_klib_table_parse(work->text, length, true, &work->table)
            == CP_KLIB_OK
        && cp_klib_table_find(&work->table, cp_symbol_local_nickname())
            >= work->table.count);
}

bool cp_symbol_keep(CpSchematic *design, size_t index, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                    CpPartWork *work, CpSchemError *error)
{
    if (design == NULL || work == NULL || error == NULL
        || index >= design->part_count) {
        return false;
    }
    Define d;
    cp_zero_bytes(&d, sizeof d);
    d.design = design;
    d.part = &design->parts[index];
    d.work = work;
    d.length = length;
    d.error = error;
    if (!index_library(&d) || !find_chain(&d, d.part->symbol_name)
        || !start_definition(&d)) {
        return false;
    }
    if (d.depth != 1U) {
        return unsupported(&d, "A local symbol that extends another symbol cannot be kept.");
    }
    const CpPartEntry *entry = &work->entries[d.chain[0]];
    copy_text(&d, entry->start, entry->end);
    if (d.out.failed) {
        return cp_schem_limit(error, d.part->library_id);
    }
    d.part->local.start = design->definition_used;
    d.part->local.length = d.out.len;
    d.part->origin = CP_ORIGIN_KEPT;
    design->definition_used += d.out.len + 1U;
    return true;
}

static bool embed_installed(CpSchematic *design, size_t index,
                            const char *share, CpPartWork *work,
                            CpSchemError *error)
{
    CpSchemPart *part = &design->parts[index];
    char library[CP_NAME_CAP];
    size_t length = 0U;
    if (!split_id(part->library_id, library, part->symbol_name)
        || !read_library(share, library, work, &length)) {
        return cp_schem_refuse(error, "symbol_not_available", part->library_id,
            "The installed symbol library cannot be read.");
    }
    char expected[32];
    (void)cp_copy(expected, sizeof expected, part->definition_hash);
    char hash[32];
    cp_symbol_hash(work->text, length, hash);
    if (part->library_hash[0] != '\0'
        && !cp_text_is(hash, part->library_hash)) {
        return cp_schem_refuse(error, "symbol_changed", part->library_id,
            "The installed library changed during the operation.");
    }
    (void)cp_copy(part->library_hash, sizeof part->library_hash, hash);
    if (!cp_symbol_embed(design, index, part->symbol_name, length, work,
                         error)) {
        return false;
    }
    if (expected[0] != '\0' && !cp_text_is(expected, part->definition_hash)) {
        return cp_schem_refuse(error, "symbol_changed", part->library_id,
            "The definition is not the definition that the part check compared.");
    }
    return true;
}

bool cp_symbol_embed_stock(CpSchematic *design, size_t index,
                           const char *share, CpPartWork *work,
                           CpSchemError *error)
{
    if (design == NULL || share == NULL || work == NULL || error == NULL
        || index >= design->part_count) {
        return false;
    }
    return embed_installed(design, index, share, work, error);
}

bool cp_symbol_embed_flag(CpSchematic *design, const char *share,
                          CpPartWork *work, CpSchemError *error)
{
    if (design == NULL || share == NULL || work == NULL || error == NULL) {
        return false;
    }
    CpSchemPart *part = &design->parts[design->part_count];
    cp_zero_bytes(part, sizeof *part);
    part->origin = CP_ORIGIN_STOCK;
    (void)cp_copy(part->library_id, sizeof part->library_id, "power:PWR_FLAG");
    if (!embed_installed(design, design->part_count, share, work, error)) {
        return false;
    }
    const CpSchemSymbolPin *pin = &design->symbol_pins[part->symbol_pin_start];
    if (part->symbol_pin_count != 1U || pin->type != CP_PIN_POWER_OUT
        || !work->symbol.power || work->symbol.power_local) {
        return cp_schem_refuse(error, "unsupported_symbol", part->library_id,
            "The installed power flag does not have exactly one power output.");
    }
    return true;
}
