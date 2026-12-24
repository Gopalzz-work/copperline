#include "sheet_pins.h"
#include "index_sort.h"
#include "sexpr_walk.h"
#include "sink.h"
#include "status.h"
#include "text.h"

/* Another program can write the file, so each step is bounded. */
enum { PIN_SALTS = 8, PIN_COUNT_CAP = 24 };

typedef struct {
    CpPinWork *w;
    const CpPinSheet *sheet;
    CpSexprReader reader;
    CpSink out;
    /* The text before this offset is in the output. */
    size_t copied;
    size_t symbol_count;
    bool changed;
} Pins;

/* The placed symbol that the reader is in. */
typedef struct {
    CpPinWord library;
    /* The definition of this sheet, when it differs from the library. */
    CpPinWord local;
    CpPinWord uuid;
    unsigned style;
    int64_t x;
    int64_t y;
    /* The offset of the last parenthesis. */
    size_t end;
} Placed;

static CpPinWord word_of(const CpSexprToken *token)
{
    const CpPinWord word = {token->start, token->len,
        (bool)(token->kind == CP_SEXPR_TOKEN_ATOM)};
    return word;
}

/* The character of an escape in a string. The reader refuses other ones. */
static char escaped(char c)
{
    if (c == 'n') {
        return '\n';
    }
    if (c == 'r') {
        return '\r';
    }
    return (char)(c == 't' ? '\t' : c);
}

/* Read one character of a word and go to the next one. In an atom, a backslash
 * is a usual character. */
static unsigned char take_char(const char *text, const CpPinWord *word,
                               size_t *at)
{
    char c = text[word->start + *at];
    (*at)++;
    if (c == '\\' && !word->atom && *at < word->length) {
        c = escaped(text[word->start + *at]);
        (*at)++;
    }
    return (unsigned char)c;
}

static int compare_words(const char *text, const CpPinWord *left,
                         const CpPinWord *right)
{
    size_t i = 0U;
    size_t k = 0U;
    while (i < left->length && k < right->length) {
        const unsigned char a = take_char(text, left, &i);
        const unsigned char b = take_char(text, right, &k);
        if (a != b) {
            return a < b ? -1 : 1;
        }
    }
    if (i < left->length) {
        return 1;
    }
    return k < right->length ? -1 : 0;
}

/* The start of the group whose keyword the reader read last. */
static size_t group_start(const CpSexprReader *r)
{
    size_t at = r->pos;
    while (at > 0U && r->text[at - 1U] != '(') {
        at--;
    }
    return at > 0U ? at - 1U : 0U;
}

static CpKlibStatus take_word(CpSexprReader *r, CpPinWord *out)
{
    CpSexprToken token;
    const CpKlibStatus status = cp_walk_next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    if (token.kind != CP_SEXPR_TOKEN_ATOM
        && token.kind != CP_SEXPR_TOKEN_STRING) {
        return CP_KLIB_MALFORMED;
    }
    *out = word_of(&token);
    return CP_KLIB_OK;
}

/* Leave the child group, also when its content was read to the end. */
static CpKlibStatus leave(CpSexprReader *r, unsigned depth, CpKlibStatus status)
{
    return status == CP_KLIB_OK && r->depth > depth
        ? cp_walk_skip(r, depth + 1U) : status;
}

/* Definitions */

/* Take the last number from the name of a unit, which is BASE_UNIT_STYLE. */
static bool read_last(const char *text, CpPinWord *name, unsigned *out)
{
    size_t digits = 0U;
    unsigned value = 0U;
    unsigned scale = 1U;
    while (digits < name->length && digits < 9U) {
        const char c = text[name->start + name->length - 1U - digits];
        if (c < '0' || c > '9') {
            break;
        }
        value += scale * (unsigned)(c - '0');
        scale *= 10U;
        digits++;
    }
    if (digits == 0U || digits >= name->length
        || text[name->start + name->length - 1U - digits] != '_') {
        return false;
    }
    name->length -= digits + 1U;
    *out = value;
    return true;
}

/* Only the number and the body style count here. So the limits of the library
 * reader for a part number and for the notation [1-9] have no effect. KiCad
 * keeps such a text as it is. */
static CpKlibStatus take_pin(Pins *p, unsigned style)
{
    char word[CP_WALK_WORD_CAP];
    CpPinWork *w = p->w;
    const unsigned depth = p->reader.depth;
    if (w->pin_count >= (size_t)CP_PINS_MAX) {
        return CP_KLIB_LIMIT;
    }
    CpPinDefined *pin = &w->pins[w->pin_count];
    cp_zero_bytes(pin, sizeof *pin);
    pin->style = style;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&p->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "number")) {
            status = take_word(&p->reader, &pin->number);
        }
        status = leave(&p->reader, depth, status);
    }
    w->pin_count++;
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* KiCad reads no object of a sheet that has another name of a unit, and it
 * gives no error. So such a sheet is malformed here. */
static CpKlibStatus take_unit(Pins *p)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = p->reader.depth;
    unsigned style = 0U;
    unsigned unit = 0U;
    CpPinWord name = {0U, 0U, false};
    CpKlibStatus status = take_word(&p->reader, &name);
    if (status == CP_KLIB_OK
        && (!read_last(p->sheet->text, &name, &style)
            || !read_last(p->sheet->text, &name, &unit))) {
        return CP_KLIB_MALFORMED;
    }
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&p->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "pin")) {
            status = take_pin(p, style);
        }
        status = leave(&p->reader, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* A pin outside the units is in each unit and each body style. */
static CpKlibStatus take_definition(Pins *p)
{
    char word[CP_WALK_WORD_CAP];
    CpPinWork *w = p->w;
    const unsigned depth = p->reader.depth;
    if (w->definition_count >= (size_t)CP_PINS_MAX_DEFINITIONS) {
        return CP_KLIB_LIMIT;
    }
    CpPinDefinition *definition = &w->definitions[w->definition_count];
    cp_zero_bytes(definition, sizeof *definition);
    definition->start = w->pin_count;
    CpKlibStatus status = take_word(&p->reader, &definition->name);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&p->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "symbol")) {
            status = take_unit(p);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "pin")) {
            status = take_pin(p, 0U);
        }
        status = leave(&p->reader, depth, status);
    }
    w->definition_count++;
    definition->count = w->pin_count - definition->start;
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static CpKlibStatus take_definitions(Pins *p)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = p->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&p->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "symbol")) {
            status = take_definition(p);
        }
        status = leave(&p->reader, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* Placed symbols */

static CpKlibStatus take_uuid(Pins *p, CpPinEntry *entry)
{
    const CpKlibStatus status = cp_walk_text(&p->reader, entry->uuid,
                                             sizeof entry->uuid);
    entry->known = (bool)(status == CP_KLIB_OK
                          && cp_marks_has_id(p->sheet->known, entry->uuid));
    if (status == CP_KLIB_LIMIT && p->reader.error == CP_SEXPR_OK) {
        return CP_KLIB_OK;
    }
    return status;
}

static CpKlibStatus take_entry(Pins *p)
{
    char word[CP_WALK_WORD_CAP];
    CpPinWork *w = p->w;
    CpSexprReader *r = &p->reader;
    const unsigned depth = r->depth;
    const size_t start = group_start(r);
    if (w->entry_count >= (size_t)CP_PINS_MAX) {
        return CP_KLIB_LIMIT;
    }
    CpPinEntry *entry = &w->entries[w->entry_count];
    cp_zero_bytes(entry, sizeof *entry);
    CpKlibStatus status = take_word(r, &entry->number);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(r, word);
        const size_t child = group_start(r);
        const bool alternate = cp_text_is(word, "alternate");
        if (status == CP_KLIB_OK && cp_text_is(word, "uuid")) {
            status = take_uuid(p, entry);
        }
        status = leave(r, depth, status);
        if (status == CP_KLIB_OK && alternate) {
            entry->alternate.start = child;
            entry->alternate.length = r->pos - child;
        }
    }
    entry->group.start = start;
    entry->group.length = r->pos - start;
    w->entry_count++;
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static CpKlibStatus take_part(Pins *p, const char *word, Placed *placed)
{
    CpSexprReader *r = &p->reader;
    if (cp_text_is(word, "lib_id")) {
        return take_word(r, &placed->library);
    }
    if (cp_text_is(word, "lib_name")) {
        return take_word(r, &placed->local);
    }
    if (cp_text_is(word, "uuid")) {
        return take_word(r, &placed->uuid);
    }
    if (cp_text_is(word, "at")) {
        return cp_walk_point(r, &placed->x, &placed->y);
    }
    if (cp_text_is(word, "body_style") || cp_text_is(word, "convert")) {
        return cp_walk_version(r, &placed->style);
    }
    return cp_text_is(word, "pin") ? take_entry(p) : CP_KLIB_OK;
}

static const CpPinDefinition *find_definition(const Pins *p,
                                              const Placed *placed)
{
    const CpPinWord *name = placed->local.length > 0U ? &placed->local
                                                      : &placed->library;
    for (size_t i = 0U; i < p->w->definition_count; ++i) {
        if (compare_words(p->sheet->text, &p->w->definitions[i].name, name)
            == 0) {
            return &p->w->definitions[i];
        }
    }
    return NULL;
}

/* Lists */

static int order_pin(const void *context, size_t left, size_t right)
{
    const Pins *p = context;
    const int order = compare_words(p->sheet->text, &p->w->pins[left].number,
                                    &p->w->pins[right].number);
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

/* The known entries of one number come first. */
static int order_entry(const void *context, size_t left, size_t right)
{
    const Pins *p = context;
    const CpPinEntry *a = &p->w->entries[left];
    const CpPinEntry *b = &p->w->entries[right];
    const int order = compare_words(p->sheet->text, &a->number, &b->number);
    if (order != 0 || a->known != b->known) {
        return order != 0 ? order : (a->known ? -1 : 1);
    }
    return left < right ? -1 : (int)(left > right);
}

/* The pins of the definition in this body style, in the order of the numbers. */
static size_t list_pins(const Pins *p, const CpPinDefinition *definition,
                        unsigned style)
{
    CpPinWork *w = p->w;
    size_t count = 0U;
    for (size_t i = 0U; i < definition->count; ++i) {
        const size_t at = definition->start + i;
        if (w->pins[at].style == 0U || w->pins[at].style == style) {
            w->pin_order[count] = at;
            count++;
        }
    }
    cp_index_sort(w->pin_order, count, order_pin, p);
    return count;
}

/* The pins of one number, and the entries that the symbol has for it. */
typedef struct {
    size_t pin;
    size_t pins;
    size_t entry;
    size_t entries;
    size_t known;
} Group;

static void next_group(const Pins *p, size_t pin_count, Group *g)
{
    const CpPinWork *w = p->w;
    const char *text = p->sheet->text;
    g->pin += g->pins;
    g->entry += g->entries;
    g->pins = 0U;
    g->entries = 0U;
    g->known = 0U;
    if (g->pin >= pin_count) {
        return;
    }
    const CpPinWord *number = &w->pins[w->pin_order[g->pin]].number;
    while (g->pin + g->pins < pin_count
           && compare_words(text, number,
                  &w->pins[w->pin_order[g->pin + g->pins]].number) == 0) {
        g->pins++;
    }
    while (g->entry < w->entry_count
           && compare_words(text,
                  &w->entries[w->entry_order[g->entry]].number, number) < 0) {
        g->entry++;
    }
    while (g->entry + g->entries < w->entry_count) {
        const CpPinEntry *entry =
            &w->entries[w->entry_order[g->entry + g->entries]];
        if (compare_words(text, &entry->number, number) != 0) {
            break;
        }
        g->known += entry->known ? 1U : 0U;
        g->entries++;
    }
}

static bool is_complete(const Pins *p, size_t pin_count)
{
    Group g = {0U, 0U, 0U, 0U, 0U};
    for (next_group(p, pin_count, &g); g.pins > 0U;
         next_group(p, pin_count, &g)) {
        if (g.known < g.pins) {
            return false;
        }
    }
    return true;
}

/* Output */

static void copy_to(Pins *p, size_t end)
{
    cp_sink_bytes(&p->out, &p->sheet->text[p->copied], end - p->copied);
    p->copied = end;
}

static void copy_word(Pins *p, const CpPinWord *word)
{
    cp_sink_bytes(&p->out, &p->sheet->text[word->start], word->length);
}

/* Write a word as a string. */
static void copy_string(Pins *p, const CpPinWord *word)
{
    cp_sink_text(&p->out, "\"");
    for (size_t i = 0U; word->atom && i < word->length; ++i) {
        const char *at = &p->sheet->text[word->start + i];
        cp_sink_text(&p->out, *at == '\\' ? "\\" : "");
        cp_sink_bytes(&p->out, at, 1U);
    }
    if (!word->atom) {
        copy_word(p, word);
    }
    cp_sink_text(&p->out, "\"");
}

static bool is_used(const CpPinSheet *sheet, const char *uuid)
{
    return (bool)(cp_marks_has_id(sheet->own, uuid)
                  || cp_marks_has_id(sheet->known, uuid));
}

/* The symbol and the pin are places in this file, so no two pins of the file
 * have equal parts. */
static bool make_uuid(const Pins *p, size_t pin, char out[CP_UUID_TEXT_CAP])
{
    char symbol[PIN_COUNT_CAP];
    char number[PIN_COUNT_CAP];
    CpText text;
    cp_text_init(&text, symbol, sizeof symbol);
    cp_text_uint(&text, (unsigned long long)p->symbol_count);
    cp_text_init(&text, number, sizeof number);
    cp_text_uint(&text, (unsigned long long)pin);
    for (unsigned i = 0U; i < (unsigned)PIN_SALTS; ++i) {
        const char salt[2] = {(char)('0' + (int)i), '\0'};
        const char *const parts[] = {"copperline.pin.v1", p->sheet->file,
                                     symbol, number, salt};
        if (!cp_uuid_v5(parts, sizeof parts / sizeof parts[0], out)) {
            return false;
        }
        if (!is_used(p->sheet, out)) {
            return true;
        }
    }
    return false;
}

/* A symbol without a UUID has a random one in each run. Then the UUID of the
 * place is empty, and the position identifies the finding. */
static CpKlibStatus keep_place(const Pins *p, const char *uuid,
                               const Placed *placed, bool twice)
{
    CpPinWork *w = p->w;
    const size_t length = placed->uuid.length < (size_t)CP_UUID_CAP
        ? placed->uuid.length : 0U;
    if (w->place_count >= (size_t)CP_PINS_MAX) {
        return CP_KLIB_LIMIT;
    }
    CpPinPlace *place = &w->places[w->place_count];
    (void)cp_copy(place->uuid, sizeof place->uuid, uuid);
    cp_copy_bytes(place->symbol, &p->sheet->text[placed->uuid.start], length);
    place->symbol[length] = '\0';
    place->x = placed->x;
    place->y = placed->y;
    place->twice = twice;
    w->place_count++;
    return CP_KLIB_OK;
}

/* KiCad gives two pins with one number to the entries of the file at random. */
static bool is_random(const Group *g)
{
    return (bool)(g->known > 0U && (g->pins > 1U || g->known > 1U));
}

/* The first pin off the grid can then be each pin of the symbol. */
static CpKlibStatus keep_known(const Pins *p, size_t pin_count,
                               const Placed *placed)
{
    const CpPinWork *w = p->w;
    bool found = false;
    Group g = {0U, 0U, 0U, 0U, 0U};
    for (next_group(p, pin_count, &g); g.pins > 0U;
         next_group(p, pin_count, &g)) {
        found = (bool)(found || is_random(&g));
    }
    g = (Group){0U, 0U, 0U, 0U, 0U};
    CpKlibStatus status = CP_KLIB_OK;
    for (next_group(p, pin_count, &g);
         found && g.pins > 0U && status == CP_KLIB_OK;
         next_group(p, pin_count, &g)) {
        for (size_t i = 0U; i < g.known && status == CP_KLIB_OK; ++i) {
            status = keep_place(p, w->entries[w->entry_order[g.entry + i]].uuid,
                                placed, is_random(&g));
        }
    }
    return status;
}

/* Add the absent pins of one number. An entry without a known UUID keeps the
 * other function of the pin. */
static CpKlibStatus add_group(Pins *p, const Group *g, const Placed *placed)
{
    CpPinWork *w = p->w;
    for (size_t i = g->known; i < g->pins; ++i) {
        char uuid[CP_UUID_TEXT_CAP];
        const size_t pin = w->pin_order[g->pin + i];
        if (!make_uuid(p, pin, uuid)) {
            return CP_KLIB_LIMIT;
        }
        cp_sink_text(&p->out, "(pin ");
        copy_string(p, &w->pins[pin].number);
        cp_sink_text(&p->out, " (uuid \"");
        cp_sink_text(&p->out, uuid);
        cp_sink_text(&p->out, "\")");
        if (i < g->entries) {
            copy_word(p, &w->entries[w->entry_order[g->entry + i]].alternate);
        }
        cp_sink_text(&p->out, ")\n");
        /* A full output needs no more pins. */
        const CpKlibStatus status = cp_sink_overflowed(&p->out)
            ? CP_KLIB_LIMIT : keep_place(p, uuid, placed, false);
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_OK;
}

static CpKlibStatus add_groups(Pins *p, size_t pin_count, const Placed *placed)
{
    Group g = {0U, 0U, 0U, 0U, 0U};
    CpKlibStatus status = CP_KLIB_OK;
    for (next_group(p, pin_count, &g); g.pins > 0U && status == CP_KLIB_OK;
         next_group(p, pin_count, &g)) {
        status = add_group(p, &g, placed);
    }
    return status;
}

/* The known pins stay at their place and thus first. */
static CpKlibStatus complete_symbol(Pins *p, const Placed *placed)
{
    CpPinWork *w = p->w;
    const CpPinDefinition *definition = find_definition(p, placed);
    if (definition == NULL) {
        return CP_KLIB_OK;
    }
    const size_t count = list_pins(p, definition,
                                   placed->style == 0U ? 1U : placed->style);
    cp_index_order(w->entry_order, w->entry_count, order_entry, p);
    const CpKlibStatus status = keep_known(p, count, placed);
    if (status != CP_KLIB_OK || is_complete(p, count)) {
        return status;
    }
    p->changed = true;
    for (size_t i = 0U; i < w->entry_count; ++i) {
        if (!w->entries[i].known) {
            copy_to(p, w->entries[i].group.start);
            p->copied += w->entries[i].group.length;
        }
    }
    copy_to(p, placed->end);
    return add_groups(p, count, placed);
}

static CpKlibStatus take_symbol(Pins *p)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = p->reader.depth;
    Placed placed;
    cp_zero_bytes(&placed, sizeof placed);
    p->w->entry_count = 0U;
    p->symbol_count++;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&p->reader, word);
        status = status == CP_KLIB_OK ? take_part(p, word, &placed) : status;
        status = leave(&p->reader, depth, status);
    }
    if (status != CP_KLIB_END) {
        return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
    }
    placed.end = p->reader.pos - 1U;
    return complete_symbol(p, &placed);
}

/* The first pass reads the definitions, and the second one the symbols. */
static CpKlibStatus read_sheet(Pins *p, bool symbols)
{
    char word[CP_WALK_WORD_CAP];
    CpKlibStatus status = cp_walk_open(&p->reader, p->sheet->text,
                                       p->sheet->length, "kicad_sch");
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&p->reader, word);
        if (status == CP_KLIB_OK && !symbols
            && cp_text_is(word, "lib_symbols")) {
            status = take_definitions(p);
        } else if (status == CP_KLIB_OK && symbols
                   && cp_text_is(word, "symbol")) {
            status = take_symbol(p);
        }
        status = leave(&p->reader, 1U, status);
    }
    if (status == CP_KLIB_OK) {
        return CP_KLIB_LIMIT;
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

void cp_pins_reset(CpPinWork *work)
{
    if (work != NULL) {
        work->place_count = 0U;
        work->sorted_count = 0U;
    }
}

CpKlibStatus cp_pins_complete(CpPinWork *work, const CpPinSheet *sheet,
                              char *out, size_t cap, size_t *written)
{
    if (work == NULL || sheet == NULL || out == NULL || written == NULL
        || sheet->text == NULL || sheet->file == NULL || sheet->own == NULL
        || sheet->known == NULL) {
        return CP_KLIB_MALFORMED;
    }
    Pins p;
    cp_zero_bytes(&p, sizeof p);
    p.w = work;
    p.sheet = sheet;
    cp_sink_buffer(&p.out, out, cap);
    work->definition_count = 0U;
    work->pin_count = 0U;
    *written = 0U;
    CpKlibStatus status = read_sheet(&p, false);
    status = status == CP_KLIB_OK ? read_sheet(&p, true) : status;
    if (status != CP_KLIB_OK || !p.changed) {
        return status;
    }
    copy_to(&p, sheet->length);
    if (cp_sink_overflowed(&p.out)) {
        return CP_KLIB_LIMIT;
    }
    *written = p.out.len;
    return CP_KLIB_OK;
}

static int order_place(const void *context, size_t left, size_t right)
{
    const CpPinWork *w = context;
    const int order = cp_string_compare(w->places[left].uuid,
                                        w->places[right].uuid);
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

const CpPinPlace *cp_pins_place(CpPinWork *work, const char *uuid)
{
    if (work == NULL || uuid == NULL) {
        return NULL;
    }
    if (work->sorted_count != work->place_count) {
        cp_index_order(work->place_order, work->place_count, order_place, work);
        work->sorted_count = work->place_count;
    }
    size_t low = 0U;
    size_t high = work->place_count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const CpPinPlace *place = &work->places[work->place_order[middle]];
        const int order = cp_string_compare(place->uuid, uuid);
        if (order == 0) {
            return place;
        }
        low = order < 0 ? middle + 1U : low;
        high = order < 0 ? high : middle;
    }
    return NULL;
}

/* KiCad gives the text "Symbol R1 Pin 1 [NAME, TYPE, SHAPE]", and the pin is not
 * certain. The first two words are equal for each pin of the symbol. */
static void keep_symbol_text(CpSnapshot *snapshot, CpSnapItem *item)
{
    char words[CP_TEXT_CAP];
    CpText out;
    unsigned spaces = 0U;
    const char *text = cp_snap_text(snapshot, item->text);
    cp_text_init(&out, words, sizeof words);
    for (size_t i = 0U; text[i] != '\0' && !out.failed; ++i) {
        spaces += text[i] == ' ' ? 1U : 0U;
        if (spaces == 2U) {
            break;
        }
        cp_text_char(&out, text[i]);
    }
    item->text = cp_snap_store(snapshot, words);
}

static void settle_item(CpPinWork *work, CpSnapshot *snapshot,
                        CpSnapItem *item, bool off_grid)
{
    const CpPinPlace *place = cp_pins_place(work,
                                            cp_snap_text(snapshot, item->uuid));
    if (place == NULL) {
        return;
    }
    if (off_grid) {
        item->uuid = cp_snap_store(snapshot, place->symbol);
        item->x = place->x;
        item->y = place->y;
        keep_symbol_text(snapshot, item);
    } else if (place->twice) {
        item->uuid = 0U;
    }
}

void cp_pins_settle(CpPinWork *work, CpSnapshot *snapshot)
{
    for (size_t i = 0U; work != NULL && snapshot != NULL
                        && i < snapshot->finding_count; ++i) {
        const CpSnapFinding *finding = &snapshot->findings[i];
        const bool off_grid = cp_text_is(cp_snap_text(snapshot, finding->rule),
                                         "endpoint_off_grid");
        for (size_t k = 0U; k < finding->items.count; ++k) {
            settle_item(work, snapshot,
                        &snapshot->items[finding->items.start + k], off_grid);
        }
    }
}
