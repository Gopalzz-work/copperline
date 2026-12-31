#include "object_inputs.h"
#include "index_sort.h"
#include "text.h"

/* The texts of an object that a rule can read. */
typedef enum {
    TEXT_ALL = 0,
    /* The references of a symbol, and the page numbers of a sheet. A new
     * annotation changes no other text. */
    TEXT_USES = 1,
    TEXT_NAME = 2,
    TEXT_FIELD_NAMES = 3,
    TEXT_FOOTPRINT = 4,
    TEXT_CLASS = 5,
    TEXT_LIBRARY = 6,
    TEXT_COUNT = 7
} TextKind;

typedef enum {
    OBJECT_OTHER = 0,
    OBJECT_SYMBOL = 1,
    OBJECT_SHEET = 2
} ObjectKind;

typedef enum {
    MEMBER_OTHER = 0,
    MEMBER_PROPERTY = 1,
    MEMBER_USES = 2,
    MEMBER_PIN = 3,
    MEMBER_LIBRARY = 4,
    MEMBER_LOCAL = 5,
    MEMBER_COUNT = 6,
    MEMBER_NONE = 7
} Member;

/* One object of a sheet file. depth is that of the open object. index is the
 * number of the texts of the member. field and name are those of a property. */
typedef struct {
    CpObjectInputs *w;
    CpSexprReader r;
    ObjectKind kind;
    unsigned depth;
    Member member;
    size_t index;
    TextKind field;
    CpSexprToken name;
    CpTextInputs texts[TEXT_COUNT];
    uint64_t library;
    uint64_t local;
    /* The library of the symbol, and that of its footprint. */
    CpLibraryName libraries[CP_TABLE_COUNT];
} Object;

static uint64_t hash_text(const char *text)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, text);
    return hash;
}

static void add_text(Object *x, TextKind kind, const CpSexprToken *token)
{
    cp_text_inputs_add(&x->w->project, &x->texts[kind],
                       &x->r.text[token->start], token->len);
}

/* Definitions */

static CpKlibStatus read_definitions(CpObjectInputs *w, CpSexprReader *r)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = r->depth;
    CpKlibStatus status = cp_walk_child(r, word);
    while (status == CP_KLIB_OK) {
        if (!cp_text_is(word, "symbol")) {
            status = cp_walk_skip(r, depth + 1U);
        } else if (w->definition_count >= (size_t)CP_RV_MAX_DEFINITIONS) {
            status = CP_KLIB_LIMIT;
        } else {
            status = cp_symbol_inputs_read(&w->project, r,
                &w->definitions[w->definition_count], w->text, sizeof w->text);
            w->definition_count++;
        }
        status = status == CP_KLIB_OK ? cp_walk_child(r, word) : status;
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static const CpSymbolInputs *find_definition(const CpObjectInputs *w,
                                             uint64_t name)
{
    for (size_t i = 0U; i < w->definition_count; ++i) {
        if (w->definitions[i].name == name) {
            return &w->definitions[i];
        }
    }
    return NULL;
}

uint64_t cp_objects_pins(const CpObjectInputs *work, const char *name)
{
    const CpSymbolInputs *own = find_definition(work, hash_text(name));
    return own == NULL ? 0U : own->pins;
}

/* Slots */

static int order_slot(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpObjectInputs *w = context;
    const uint64_t a = w->slots[left].uuid;
    const uint64_t b = w->slots[right].uuid;
    if (a == b) {
        return left < right ? -1 : (int)(left > right);
    }
    return a < b ? -1 : 1;
}

void cp_objects_start(CpObjectInputs *work)
{
    work->sheets = 0U;
    work->file = 0U;
    work->lost = false;
    work->definition_count = 0U;
    work->slot_count = 0U;
    cp_zero_bytes(work->slots, sizeof work->slots);
}

void cp_objects_sort(CpObjectInputs *work)
{
    for (size_t i = 0U; i < (size_t)CP_OBJECT_MAX_SLOTS; ++i) {
        if (work->slots[i].inputs != 0U) {
            work->slot_order[work->slot_count] = i;
            work->slot_count++;
        }
    }
    cp_index_sort(work->slot_order, work->slot_count, order_slot, work);
}

/* The first place in the order with this UUID, or the number of slots. */
static size_t find_slot(const CpObjectInputs *w, uint64_t uuid)
{
    size_t low = 0U;
    size_t high = w->slot_count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const bool before =
            (bool)(w->slots[w->slot_order[middle]].uuid < uuid);
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    return low < w->slot_count && w->slots[w->slot_order[low]].uuid == uuid
        ? low : w->slot_count;
}

/* Objects */

static Member member_of(const Object *x, const CpSexprToken *token)
{
    static const struct {
        const char *word;
        Member member;
    } words[] = {{"property", MEMBER_PROPERTY}, {"instances", MEMBER_USES},
        {"pin", MEMBER_PIN}, {"lib_id", MEMBER_LIBRARY},
        {"lib_name", MEMBER_LOCAL}, {"unit", MEMBER_COUNT},
        {"body_style", MEMBER_COUNT}, {"convert", MEMBER_COUNT},
        {"uuid", MEMBER_NONE}, {"effects", MEMBER_NONE}};
    size_t i = 0U;
    while (i < sizeof words / sizeof words[0]
           && !cp_sexpr_token_is(&x->r, token, words[i].word)) {
        i++;
    }
    const Member own = i < sizeof words / sizeof words[0] ? words[i].member
                                                          : MEMBER_OTHER;
    return own == MEMBER_PIN && x->kind == OBJECT_SYMBOL ? MEMBER_NONE : own;
}

static TextKind field_of(const Object *x, const char *name)
{
    static const struct {
        const char *name;
        TextKind text;
        ObjectKind kind;
    } fields[] = {{"Reference", TEXT_USES, OBJECT_SYMBOL},
        {"Value", TEXT_NAME, OBJECT_SYMBOL},
        {"Footprint", TEXT_FOOTPRINT, OBJECT_SYMBOL},
        {"Sheetname", TEXT_NAME, OBJECT_SHEET},
        {"Sheet name", TEXT_NAME, OBJECT_SHEET}};
    if (cp_text_is(name, "Netclass")) {
        return TEXT_CLASS;
    }
    for (size_t i = 0U; i < sizeof fields / sizeof fields[0]; ++i) {
        if (fields[i].kind == x->kind && cp_text_is(name, fields[i].name)) {
            return fields[i].text;
        }
    }
    return TEXT_ALL;
}

/* The decoded text of a token, or the empty text for a long one. */
static const char *text_of(Object *x, const CpSexprToken *token)
{
    return cp_sexpr_token_text(&x->r, token, x->w->text, sizeof x->w->text)
        == CP_SEXPR_OK ? x->w->text : "";
}

/* A long text can have the name of each library. */
static void take_library(Object *x, CpTableKind table,
                         const CpSexprToken *token)
{
    const char *text = text_of(x, token);
    x->libraries[table] = cp_project_library_name(text);
    x->libraries[table].any = (bool)(x->libraries[table].any
        || (token->len > 0U && text[0] == '\0'));
}

/* A field without a value says nothing: a new format can add one. "~" is the empty
 * text in a file before KiCad 10. */
static bool is_empty(const Object *x, const CpSexprToken *token)
{
    return (bool)(token->len == 0U
                  || (token->len == 1U && x->r.text[token->start] == '~'));
}

/* The name has a space at an end. */
static bool is_spaced(const Object *x, const CpSexprToken *token)
{
    if (token->len == 0U) {
        return false;
    }
    const char first = x->r.text[token->start];
    const char last = x->r.text[token->start + token->len - 1U];
    return (bool)(first == ' ' || first == '\t' || first == '\\'
                  || last == ' ' || last == '\t');
}

/* The value belongs to the name, so two fields that change their values are not
 * the same. */
static void take_value(Object *x, const CpSexprToken *token)
{
    const TextKind kind = x->field == TEXT_USES ? TEXT_USES : TEXT_ALL;
    uint64_t hash = CP_HASH_START;
    const bool empty = is_empty(x, token);
    if (!empty || is_spaced(x, &x->name)) {
        add_text(x, TEXT_FIELD_NAMES, &x->name);
    }
    if (empty) {
        return;
    }
    cp_hash_fnv1a_update(&hash,
        (const unsigned char *)&x->r.text[x->name.start], x->name.len);
    cp_hash_fnv1a_update(&hash,
        (const unsigned char *)&x->r.text[token->start], token->len);
    cp_hash_add(&x->texts[kind].sum, hash);
    add_text(x, kind, token);
    if (x->field != TEXT_ALL && x->field != TEXT_USES) {
        add_text(x, x->field, token);
    }
    if (x->field == TEXT_FOOTPRINT) {
        take_library(x, CP_TABLE_FOOTPRINTS, token);
    }
}

/* The first text of a property is its name, and the second one its value. */
static void take_property(Object *x, const CpSexprToken *token)
{
    if (x->index == 0U) {
        x->field = field_of(x, text_of(x, token));
        x->name = *token;
    } else if (x->index == 1U) {
        take_value(x, token);
    }
}

static void take_string(Object *x, const CpSexprToken *token)
{
    const bool direct = (bool)(x->r.depth == x->depth + 1U);
    if (x->r.depth == x->depth) {
        /* The text of a label or of a note. */
        add_text(x, TEXT_NAME, token);
        add_text(x, TEXT_ALL, token);
        return;
    }
    if (x->member == MEMBER_USES || x->member == MEMBER_OTHER) {
        add_text(x, x->member == MEMBER_USES ? TEXT_USES : TEXT_ALL, token);
    } else if (direct && x->member == MEMBER_PROPERTY) {
        take_property(x, token);
    } else if (direct && x->member == MEMBER_PIN) {
        add_text(x, TEXT_ALL, token);
    } else if (direct && x->member == MEMBER_LIBRARY) {
        add_text(x, TEXT_LIBRARY, token);
        add_text(x, TEXT_ALL, token);
        x->library = hash_text(text_of(x, token));
        take_library(x, CP_TABLE_SYMBOLS, token);
    } else if (direct && x->member == MEMBER_LOCAL) {
        x->local = hash_text(text_of(x, token));
    }
    x->index++;
}

/* Read the texts of the object. x has the reader after the keyword. */
static CpKlibStatus read_texts(Object *x)
{
    CpKlibStatus status = CP_KLIB_OK;
    bool opened = false;
    while (status == CP_KLIB_OK && x->r.depth >= x->depth) {
        CpSexprToken token;
        status = cp_walk_next(&x->r, &token);
        if (status != CP_KLIB_OK) {
            break;
        }
        if (opened && x->r.depth == x->depth + 1U) {
            x->member = member_of(x, &token);
            x->index = 0U;
            x->field = TEXT_ALL;
        } else if (token.kind == CP_SEXPR_TOKEN_STRING) {
            take_string(x, &token);
        } else if (token.kind == CP_SEXPR_TOKEN_ATOM
                   && x->member == MEMBER_COUNT) {
            add_text(x, TEXT_USES, &token);
        }
        opened = (bool)(token.kind == CP_SEXPR_TOKEN_OPEN);
    }
    return status;
}

/* The inputs from the definition of the symbol. Without one, only KiCad knows
 * them. */
static void add_definition(const Object *x, CpObjectSlot *slot)
{
    const unsigned inputs = slot->inputs & ((unsigned)CP_INPUT_DEFINITION
        | (unsigned)CP_INPUT_FILTERS | (unsigned)CP_INPUT_SYMBOL_TEXTS);
    if (inputs == 0U || x->kind != OBJECT_SYMBOL) {
        return;
    }
    const CpSymbolInputs *own = find_definition(x->w,
        x->local != 0U ? x->local : x->library);
    if (own == NULL) {
        slot->text.unknown = true;
        return;
    }
    uint64_t hash = CP_HASH_START;
    cp_input_number(&hash, (inputs & (unsigned)CP_INPUT_DEFINITION) != 0U
        ? own->all : 0U);
    cp_input_number(&hash, (inputs & (unsigned)CP_INPUT_FILTERS) != 0U
        ? own->filters : 0U);
    cp_hash_add(&slot->text.sum, hash);
    if ((inputs & (unsigned)CP_INPUT_SYMBOL_TEXTS) != 0U) {
        cp_text_inputs_join(&slot->text, &own->texts);
    }
}

/* The rule of the footprints reads the library of the footprint, and the other
 * rules read that of the symbol. */
static void add_library(const Object *x, CpObjectSlot *slot)
{
    const bool footprint =
        (bool)((slot->inputs & (unsigned)CP_INPUT_FOOTPRINT) != 0U);
    const CpTableKind table = footprint ? CP_TABLE_FOOTPRINTS : CP_TABLE_SYMBOLS;
    CpLibraryName library = x->libraries[table];
    slot->library = CP_HASH_START;
    slot->outside = false;
    if ((slot->inputs & (unsigned)CP_INPUT_LIBRARIES) == 0U) {
        return;
    }
    /* A variable can have the name of each library. */
    library.any = (bool)(library.any
        || (footprint && x->texts[TEXT_FOOTPRINT].variable));
    slot->outside = (bool)!cp_project_library(&x->w->project, table, library,
                                              &slot->library);
}

static void fill_slot(const Object *x, CpObjectSlot *slot)
{
    static const struct {
        unsigned input;
        TextKind text;
    } parts[] = {{CP_INPUT_NAME, TEXT_NAME},
        {CP_INPUT_FIELD_NAMES, TEXT_FIELD_NAMES},
        {CP_INPUT_FOOTPRINT, TEXT_FOOTPRINT}, {CP_INPUT_CLASS, TEXT_CLASS},
        {CP_INPUT_LIBRARY_ID, TEXT_LIBRARY}, {CP_INPUT_TEXTS, TEXT_ALL}};
    const CpTextInputs empty = {0U, false, false};
    slot->text = empty;
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        if ((slot->inputs & parts[i].input) != 0U) {
            cp_text_inputs_join(&slot->text, &x->texts[parts[i].text]);
        }
    }
    add_definition(x, slot);
    add_library(x, slot);
    if (x->texts[TEXT_USES].variable
        && (slot->inputs & (unsigned)CP_INPUT_TEXTS) != 0U) {
        slot->text.variable = true;
    }
    /* A variable can name each field of the object and its reference. */
    if (slot->text.variable) {
        cp_text_inputs_join(&slot->text, &x->texts[TEXT_ALL]);
        cp_text_inputs_join(&slot->text, &x->texts[TEXT_USES]);
    }
}

static void take_slots(Object *x, uint64_t uuid)
{
    CpObjectInputs *w = x->w;
    for (size_t at = find_slot(w, uuid); at < w->slot_count; ++at) {
        CpObjectSlot *slot = &w->slots[w->slot_order[at]];
        if (slot->uuid != uuid) {
            break;
        }
        if (slot->file != 0U && slot->file != w->file) {
            continue;
        }
        slot->twice = (bool)(slot->found != 0U);
        slot->found = w->file;
        fill_slot(x, slot);
    }
}

/* Visit the UUIDs of the object. With NULL, only find out if a slot has one. */
static CpKlibStatus read_ids(CpObjectInputs *w, CpSexprReader *r, Object *x,
                             bool *used)
{
    const unsigned depth = r->depth;
    CpKlibStatus status = CP_KLIB_OK;
    bool opened = false;
    while (status == CP_KLIB_OK && r->depth >= depth) {
        CpSexprToken token;
        status = cp_walk_next(r, &token);
        const bool id = (bool)(status == CP_KLIB_OK && opened
                               && cp_sexpr_token_is(r, &token, "uuid"));
        opened = (bool)(token.kind == CP_SEXPR_TOKEN_OPEN);
        if (!id) {
            continue;
        }
        status = cp_walk_text(r, w->text, sizeof w->text);
        if (status != CP_KLIB_OK) {
            break;
        }
        const uint64_t uuid = hash_text(w->text);
        *used = (bool)(*used || find_slot(w, uuid) < w->slot_count);
        if (x != NULL) {
            take_slots(x, uuid);
        }
    }
    return status;
}

/* The texts of a sheet symbol and of a title block have an effect on the
 * variables of other objects. */
static CpKlibStatus read_object(CpObjectInputs *w, CpSexprReader *r,
                                const char *word, uint64_t file)
{
    const bool sheet = cp_text_is(word, "sheet");
    bool used = (bool)(sheet || cp_text_is(word, "title_block")
                       || cp_text_is(word, "sheet_instances"));
    const bool wide = used;
    Object x = {.w = w, .r = *r, .depth = r->depth, .member = MEMBER_OTHER};
    const uint64_t place = cp_objects_place(r->pos);
    used = (bool)(used || find_slot(w, place) < w->slot_count);
    CpKlibStatus status = read_ids(w, r, NULL, &used);
    if (!used || status != CP_KLIB_OK) {
        return status;
    }
    x.kind = sheet ? OBJECT_SHEET
        : cp_text_is(word, "symbol") ? OBJECT_SYMBOL : OBJECT_OTHER;
    CpSexprReader again = x.r;
    status = read_texts(&x);
    if (wide) {
        uint64_t hash = file;
        cp_input_number(&hash, x.texts[TEXT_ALL].sum);
        cp_input_number(&hash, x.texts[TEXT_USES].sum);
        cp_hash_add(&w->sheets, hash);
    }
    if (status != CP_KLIB_OK) {
        return status;
    }
    take_slots(&x, place);
    return read_ids(w, &again, &x, &used);
}

/* The place of an object in its file, after its first word. An object without a
 * UUID is known by it. No text of a UUID has this form. */
uint64_t cp_objects_place(size_t start)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, "place\n");
    cp_input_number(&hash, (uint64_t)start);
    return hash;
}

void cp_objects_read(CpObjectInputs *work, const char *file, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                     size_t length)
{
    char word[CP_WALK_WORD_CAP];
    const uint64_t name = hash_text(file);
    CpSexprReader r;
    CpKlibStatus status = cp_walk_open(&r, text, length, "kicad_sch");
    work->definition_count = 0U;
    work->file++;
    status = status == CP_KLIB_OK ? cp_walk_child(&r, word) : status;
    while (status == CP_KLIB_OK) {
        status = cp_text_is(word, "lib_symbols")
            ? read_definitions(work, &r) : read_object(work, &r, word, name);
        status = status == CP_KLIB_OK ? cp_walk_child(&r, word) : status;
    }
    work->lost = (bool)(work->lost || status != CP_KLIB_END);
}

CpObjectResult cp_objects_value(const CpObjectInputs *work, size_t slot,
                                uint64_t *hash)
{
    const CpObjectSlot *own = &work->slots[slot];
    const bool variable = own->text.variable;
    const bool classes =
        (bool)((own->inputs & (unsigned)CP_INPUT_CLASSES) != 0U);
    if (work->lost || ((variable || classes) && work->project.lost)) {
        return CP_OBJECT_LIMIT;
    }
    if (own->found == 0U) {
        return CP_OBJECT_ABSENT;
    }
    if (own->twice) {
        return CP_OBJECT_TWICE;
    }
    if (own->outside) {
        return CP_OBJECT_OUTSIDE;
    }
    cp_input_number(hash, own->text.sum);
    cp_input_number(hash, variable ? work->sheets : 0U);
    cp_input_number(hash, classes ? work->project.classes : 0U);
    cp_input_number(hash, own->library);
    return own->text.unknown ? CP_OBJECT_UNKNOWN : CP_OBJECT_GOOD;
}
