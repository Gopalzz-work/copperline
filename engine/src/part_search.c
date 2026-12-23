#include "inspect.h"
#include "part_resolve.h"
#include "platform/platform.h"
#include "text.h"

/* Search the installed symbol libraries. The installed library table gives the
 * full list, so that a search is complete only when each row was read. */

enum {
    TIER_ORDERABLE = 0,
    TIER_NAMES = 1,
    TIER_GENERIC = 16,
    TIER_SIMILAR = 64,
    TIER_UNLISTED = 65
};

/* The number of symbols between two interrupt checks. */
enum { INTERRUPT_STEP = 8 };

typedef struct {
    const CpPartRecord *record;
    const char *reviewed;
    CpPartWork *work;
    CpPartSearch *search;
    const CpKlibRow *row;
    size_t length;
    char hash[32];
} Search;

static const uint64_t hash_start = 14695981039346656037ULL;

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void cp_part_note(CpPartNotes *notes, const char *code, const char *subject,
                  const char *message)
{
    if (notes == NULL) {
        return;
    }
    notes->count++;
    if (notes->stored >= (size_t)CP_PART_MAX_NOTES) {
        return;
    }
    CpPartNote *note = &notes->items[notes->stored];
    put(note->code, sizeof note->code, code);
    put(note->subject, sizeof note->subject, subject);
    put(note->message, sizeof note->message, message);
    notes->stored++;
}

static bool hash_bytes(char out[32], const char *text, size_t len)
{
    uint64_t hash = hash_start;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, len);
    return cp_hash_format(out, hash);
}

static void library_id(char out[CP_BINDING_ID_CAP], const char *library, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *name)
{
    CpText text;
    cp_text_init(&text, out, CP_BINDING_ID_CAP);
    cp_text_add(&text, library);
    cp_text_char(&text, ':');
    cp_text_add(&text, name);
}

static void problem(const Search *s, const char *code, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_part_note(&s->search->problems, code,
                 s->row == NULL ? "sym-lib-table" : s->row->name, message);
}

/* A stopped search is never complete. */
static bool stopped(const Search *s, size_t index)
{
    if (index % (size_t)INTERRUPT_STEP != 0U || !cp_platform_interrupted()) {
        return false;
    }
    problem(s, "interrupted", "The caller stopped the search.");
    return true;
}

static void read_problem(const Search *s, CpReadStatus status)
{
    if (status == CP_READ_MISSING) {
        problem(s, "library_missing",
                "The library table names a file that is not installed.");
    } else if (status == CP_READ_LIMIT) {
        problem(s, "library_limit",
                "The library is larger than the documented budget.");
    } else {
        problem(s, "library_unreadable", "The library cannot be read.");
    }
}

static void parse_problem(const Search *s, CpKlibStatus status)
{
    if (status == CP_KLIB_LIMIT) {
        problem(s, "library_limit",
                "The library exceeds a documented parser budget.");
    } else if (status == CP_KLIB_FORMAT) {
        problem(s, "library_format",
                "The library format is not the KiCad 10 format.");
    } else {
        problem(s, "library_malformed", "The library is malformed.");
    }
}

static size_t find_entry(const CpPartWork *work, const char *name)
{
    for (size_t i = 0U; i < work->entry_count; ++i) {
        if (cp_text_is(work->entries[i].name, name)) {
            return i;
        }
    }
    return CP_KLIB_MAX_SYMBOLS;
}

static bool add_entry(const Search *s)
{
    CpPartWork *work = s->work;
    const CpKlibSymbol *symbol = &work->symbol;
    if (work->entry_count >= (size_t)CP_KLIB_MAX_SYMBOLS) {
        parse_problem(s, CP_KLIB_LIMIT);
        return false;
    }
    if (find_entry(work, symbol->name) < work->entry_count) {
        problem(s, "duplicate_symbol",
                "The library defines the same symbol name more than once.");
        return false;
    }
    CpPartEntry *entry = &work->entries[work->entry_count];
    put(entry->name, sizeof entry->name, symbol->name);
    put(entry->extends, sizeof entry->extends, symbol->extends);
    put(entry->footprint, sizeof entry->footprint, symbol->footprint);
    put(entry->filters, sizeof entry->filters, symbol->filters);
    entry->start = symbol->start;
    entry->end = symbol->end;
    entry->status = CP_MATCH_INCOMPATIBLE;
    entry->type_or_unit = false;
    entry->differences = 0U;
    entry->numbers = 0U;
    if (symbol->extends[0] == '\0') {
        cp_part_match_symbol(s->record, symbol, false, &work->match);
        entry->status = work->match.status;
        entry->type_or_unit = work->match.type_or_unit;
        entry->differences = work->match.findings.count;
        entry->numbers = work->match.numbers;
    }
    work->entry_count++;
    return true;
}

static bool read_entries(const Search *s)
{
    CpPartWork *work = s->work;
    work->entry_count = 0U;
    CpKlibStatus status = cp_klib_reader_init(&work->reader, work->text,
                                              s->length);
    for (size_t i = 0U; i <= (size_t)CP_KLIB_MAX_SYMBOLS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_klib_reader_next(&work->reader, &work->symbol);
        if (status == CP_KLIB_OK && (stopped(s, i) || !add_entry(s))) {
            return false;
        }
    }
    if (status != CP_KLIB_END) {
        parse_problem(s, status);
        return false;
    }
    /* No official library is empty. A damaged installation is not a miss. */
    if (work->entry_count == 0U) {
        problem(s, "library_empty", "The library has no symbols.");
        return false;
    }
    return true;
}

/* An alias uses the pins of its base symbol. Its own footprint and filter
 * statements replace the statements of the base. */
typedef struct {
    size_t base;
    const char *footprint;
    const char *filters;
} Definition;

static bool resolve(const Search *s, size_t index, Definition *definition)
{
    const CpPartWork *work = s->work;
    size_t at = index;
    definition->footprint = "";
    definition->filters = "";
    for (size_t depth = 0U; depth <= (size_t)CP_KLIB_MAX_ALIAS_DEPTH; ++depth) {
        const CpPartEntry *entry = &work->entries[at];
        if (definition->footprint[0] == '\0') {
            definition->footprint = entry->footprint;
        }
        if (definition->filters[0] == '\0') {
            definition->filters = entry->filters;
        }
        if (entry->extends[0] == '\0') {
            definition->base = at;
            return true;
        }
        at = find_entry(work, entry->extends);
        if (at >= work->entry_count) {
            return false;
        }
    }
    return false;
}

/* The hash of the symbol and of each symbol that it extends, down to the base.
 * Only a kept symbol needs it, and resolve was successful before. */
static void definition_hash(const Search *s, size_t index, char out[32])
{
    const CpPartWork *work = s->work;
    uint64_t hash = hash_start;
    size_t at = index;
    for (size_t depth = 0U; depth <= (size_t)CP_KLIB_MAX_ALIAS_DEPTH
                            && at < work->entry_count; ++depth) {
        const CpPartEntry *entry = &work->entries[at];
        cp_hash_fnv1a_update(&hash,
            (const unsigned char *)&work->text[entry->start],
            entry->end - entry->start);
        at = entry->extends[0] == '\0' ? work->entry_count
                                        : find_entry(work, entry->extends);
    }
    if (!cp_hash_format(out, hash)) {
        out[0] = '\0';
    }
}

typedef struct {
    unsigned tier;
    const char *name;
} Basis;

/* The record names a symbol by its orderable identifier, by a stated name or
 * by a full library identifier. All other symbols are not selected. */
static Basis classify(const Search *s, const char *name)
{
    const CpPartRecord *r = s->record;
    char id[CP_BINDING_ID_CAP];
    library_id(id, s->row->name, name);
    Basis basis = {TIER_ORDERABLE, "orderable_id"};
    if (cp_text_is(name, r->orderable_id)) {
        return basis;
    }
    basis.name = "stated_name";
    for (size_t i = 0U; i < r->symbol_name_count; ++i) {
        if (cp_text_is(name, r->symbol_names[i])) {
            basis.tier = TIER_NAMES + (unsigned)i;
            return basis;
        }
    }
    basis.name = "generic";
    for (size_t i = 0U; i < r->generic_count; ++i) {
        if (cp_text_is(id, r->generic[i])) {
            basis.tier = TIER_GENERIC + (unsigned)i;
            return basis;
        }
    }
    bool similar = cp_part_similar_name(r->orderable_id, name);
    basis.name = similar ? "similar_name" : "unlisted";
    basis.tier = similar ? (unsigned)TIER_SIMILAR : (unsigned)TIER_UNLISTED;
    return basis;
}

/* The first body style gives the pin map. */
static const CpKlibPin *symbol_pin(const CpKlibSymbol *symbol,
                                   const char *number)
{
    for (size_t i = 0U; i < symbol->pin_count; ++i) {
        if (symbol->pins[i].style <= 1U
            && cp_text_is(symbol->pins[i].number, number)) {
            return &symbol->pins[i];
        }
    }
    return NULL;
}

/* The map has one item for each footprint pad that the symbol connects. */
static void map_pins(const Search *s, CpPartCandidate *c)
{
    const CpPartRecord *r = s->record;
    c->pin_count = 0U;
    for (size_t i = 0U; i < r->pad_count; ++i) {
        const CpPartPad *pad = &r->pads[i];
        const CpKlibPin *pin = symbol_pin(&s->work->symbol, pad->number);
        if (pin == NULL) {
            continue;
        }
        CpBindingPin *item = &c->pins[c->pin_count];
        put(item->pad, sizeof item->pad, pad->number);
        put(item->number, sizeof item->number, r->pins[pad->pin].number);
        put(item->function, sizeof item->function,
            r->pins[pad->pin].function);
        put(item->name, sizeof item->name, pin->name);
        put(item->type, sizeof item->type, cp_pin_type_name(pin->type));
        item->unit = pin->unit;
        item->hidden = pin->hidden;
        c->pin_count++;
    }
}

/* Compare one kept symbol in full. */
static bool fill(const Search *s, size_t index, const Definition *definition,
                 CpPartCandidate *c)
{
    CpPartWork *work = s->work;
    const CpPartEntry *base = &work->entries[definition->base];
    CpKlibStatus status = cp_klib_symbol_at(work->text, s->length, base->start,
                                            &work->symbol);
    if (status != CP_KLIB_OK) {
        parse_problem(s, status);
        return false;
    }
    library_id(c->library_id, s->row->name, work->entries[index].name);
    c->base[0] = '\0';
    if (definition->base != index) {
        put(c->base, sizeof c->base, base->name);
    }
    put(c->library_hash, sizeof c->library_hash, s->hash);
    definition_hash(s, index, c->definition_hash);
    c->fit = cp_part_package_fit(s->record->footprint, definition->footprint,
                                 definition->filters);
    cp_part_match_symbol(s->record, &work->symbol, true, &c->match);
    map_pins(s, c);
    return true;
}

/* Keep one symbol that no proved difference rules out. It blocks a miss. */
static void add_open(const Search *s, size_t index,
                     const Definition *definition, const Basis *basis)
{
    const CpPartEntry *base = &s->work->entries[definition->base];
    const char *name = s->work->entries[index].name;
    CpPackageFit fit = cp_part_package_fit(s->record->footprint,
        definition->footprint, definition->filters);
    CpPartUnlisted *list = &s->search->unconfirmed;
    const char *reason = "unconfirmed_functions";
    if (base->type_or_unit) {
        list = &s->search->type_or_unit;
        reason = "type_or_unit_conflict";
    } else if (base->status == CP_MATCH_COMPATIBLE && fit == CP_FIT_EXCLUDED) {
        list = &s->search->excluded;
        reason = "package_filter_conflict";
    } else if (base->status == CP_MATCH_COMPATIBLE) {
        list = &s->search->unlisted;
        reason = basis->tier < (unsigned)TIER_SIMILAR
            ? "compatible_symbol" : "unlisted_compatible_symbol";
    }
    if (basis->tier == (unsigned)TIER_UNLISTED) {
        if (list->count < (size_t)CP_PART_MAX_UNLISTED) {
            library_id(list->ids[list->count], s->row->name, name);
        }
        list->count++;
    }
    CpPartOpenList *open = &s->search->open;
    if (open->count < (size_t)CP_PART_MAX_OPEN) {
        CpPartOpen *item = &open->items[open->count];
        library_id(item->library_id, s->row->name, name);
        definition_hash(s, index, item->definition_hash);
        item->reason = reason;
        item->basis = basis->name;
        item->fit = fit;
        item->differences = base->differences;
        item->numbers = base->numbers;
        item->named = (bool)(basis->tier != (unsigned)TIER_UNLISTED);
        item->compatible = (bool)(base->status == CP_MATCH_COMPATIBLE);
    }
    open->count++;
}

static bool fill_basis(const Search *s, size_t index,
                       const Definition *definition, CpPartCandidate *c)
{
    Basis basis = classify(s, s->work->entries[index].name);
    c->tier = basis.tier;
    put(c->basis, sizeof c->basis, basis.name);
    return fill(s, index, definition, c);
}

static bool add_candidate(const Search *s, size_t index,
                          const Definition *definition)
{
    CpPartSearch *search = s->search;
    if (search->candidate_count >= (size_t)CP_PART_MAX_CANDIDATES) {
        problem(s, "candidate_limit",
                "More symbols have a similar name than the documented budget.");
        return false;
    }
    CpPartCandidate *c = &search->candidates[search->candidate_count];
    if (!fill_basis(s, index, definition, c)) {
        return false;
    }
    search->candidate_count++;
    return true;
}

/* True when a must come before b. The index keeps the order of the libraries
 * for equal symbols. */
static bool agrees_better(const CpPartOpen *a, const CpPartOpen *b)
{
    if (a->named != b->named) {
        return a->named;
    }
    if (a->numbers != b->numbers) {
        return (bool)(a->numbers < b->numbers);
    }
    if (a->differences != b->differences) {
        return (bool)(a->differences < b->differences);
    }
    return (bool)(a->fit < b->fit);
}

typedef struct {
    size_t start;
    size_t middle;
    size_t end;
} Run;

/* Merge two sorted runs of order. For equal symbols, the left run is first. */
static void merge_runs(CpPartOpenList *open, const Run *run)
{
    size_t left = run->start;
    size_t right = run->middle;
    for (size_t at = run->start; at < run->end; ++at) {
        bool take_right = (bool)(right < run->end
            && (left >= run->middle
                || agrees_better(&open->items[open->order[right]],
                                 &open->items[open->order[left]])));
        open->spare[at] = open->order[take_right ? right : left];
        right += take_right ? 1U : 0U;
        left += take_right ? 0U : 1U;
    }
    for (size_t at = run->start; at < run->end; ++at) {
        open->order[at] = open->spare[at];
    }
}

static size_t least(size_t a, size_t b)
{
    return a < b ? a : b;
}

/* A stable merge sort of at most CP_PART_MAX_OPEN indexes. */
static void sort_open(CpPartOpenList *open)
{
    size_t count = least(open->count, (size_t)CP_PART_MAX_OPEN);
    for (size_t i = 0U; i < count; ++i) {
        open->order[i] = (unsigned short)i;
    }
    for (size_t width = 1U; width < count; width *= 2U) {
        for (size_t start = 0U; start < count; start += 2U * width) {
            const Run run = {start, least(start + width, count),
                             least(start + 2U * width, count)};
            merge_runs(open, &run);
        }
    }
}

static bool is_reviewed(const Search *s, const CpPartEntry *entry)
{
    char id[CP_BINDING_ID_CAP];
    library_id(id, s->row->name, entry->name);
    return (bool)(s->reviewed != NULL && cp_text_is(s->reviewed, id));
}

static bool examine(const Search *s, size_t index)
{
    const CpPartEntry *entry = &s->work->entries[index];
    CpPartSearch *search = s->search;
    Definition definition;
    if (!resolve(s, index, &definition)) {
        problem(s, "broken_alias",
                "A symbol extends a symbol that the library does not define, or the chain is longer than the documented budget.");
        return false;
    }
    if (entry->extends[0] != '\0') {
        search->aliases++;
    }
    if (is_reviewed(s, entry)) {
        if (!fill_basis(s, index, &definition, &search->reviewed)) {
            return false;
        }
        search->reviewed_found = true;
    }
    Basis basis = classify(s, entry->name);
    if (s->work->entries[definition.base].status != CP_MATCH_INCOMPATIBLE) {
        add_open(s, index, &definition, &basis);
    }
    return basis.tier == (unsigned)TIER_UNLISTED
        ? true : add_candidate(s, index, &definition);
}

static bool read_library(Search *s, const char *directory)
{
    char path[CP_PATH_CAP];
    s->length = 0U;
    s->hash[0] = '\0';
    if (!cp_path_join(path, directory, s->row->file)) {
        parse_problem(s, CP_KLIB_LIMIT);
        return false;
    }
    CpReadStatus status = cp_project_read_bounded(NULL, path, s->work->text,
                                                  CP_KLIB_MAX_BYTES,
                                                  &s->length);
    if (status != CP_READ_OK) {
        read_problem(s, status);
        return false;
    }
    return hash_bytes(s->hash, s->work->text, s->length);
}

/* True when the reviewed identifier starts with this library name. */
static bool reviewed_library(const Search *s)
{
    if (s->reviewed == NULL) {
        return false;
    }
    const char *name = s->row->name;
    size_t i = 0U;
    while (name[i] != '\0' && s->reviewed[i] == name[i]) {
        i++;
    }
    return (bool)(name[i] == '\0' && s->reviewed[i] == ':');
}

static bool search_library(Search *s, const char *directory)
{
    bool reviewed = reviewed_library(s);
    if (!s->row->supported) {
        problem(s, "unsupported_library_row",
                "Copperline cannot resolve this row of the library table.");
        return false;
    }
    if (!read_library(s, directory)) {
        return false;
    }
    s->search->reviewed_library_found =
        (bool)(s->search->reviewed_library_found || reviewed);
    if (!read_entries(s)) {
        return false;
    }
    bool ok = true;
    for (size_t i = 0U; i < s->work->entry_count; ++i) {
        if (stopped(s, i)) {
            return false;
        }
        ok = (bool)(examine(s, i) && ok);
    }
    s->search->reviewed_library_read =
        (bool)(s->search->reviewed_library_read || reviewed);
    s->search->symbols += s->work->entry_count;
    return ok;
}

static bool read_table(Search *s, const char *path)
{
    CpReadStatus read = cp_project_read_bounded(NULL, path, s->work->text,
                                                CP_MAX_TABLE_BYTES,
                                                &s->length);
    if (read != CP_READ_OK) {
        read_problem(s, read);
        return false;
    }
    CpKlibStatus status = cp_klib_table_parse(s->work->text, s->length, true,
                                              &s->work->table);
    if (status != CP_KLIB_OK) {
        parse_problem(s, status);
        return false;
    }
    if (s->work->table.count == 0U) {
        problem(s, "empty_library_table",
                "The installed library table has no libraries.");
        return false;
    }
    return hash_bytes(s->search->symbol_table_hash, s->work->text, s->length);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void cp_part_search_run(const CpPartRecord *record, const char *share,
                        const char *reviewed_symbol, CpPartWork *work,
                        CpPartSearch *search)
{
    if (record == NULL || share == NULL || work == NULL || search == NULL) {
        return;
    }
    search->status = CP_SEARCH_INCOMPLETE;
    Search s;
    cp_zero_bytes(&s, sizeof s);
    s.record = record;
    s.reviewed = reviewed_symbol;
    s.work = work;
    s.search = search;
    char table[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    char directory[CP_PATH_CAP];
    if (!cp_adapter_symbol_paths(share, table, sample)
        || !cp_path_join(directory, share, "symbols")) {
        parse_problem(&s, CP_KLIB_LIMIT);
        return;
    }
    if (!read_table(&s, table)) {
        return;
    }
    uint64_t hash = hash_start;
    search->libraries = work->table.count;
    for (size_t i = 0U; i < work->table.count; ++i) {
        s.row = &work->table.rows[i];
        if (stopped(&s, 0U)) {
            return;
        }
        if (search_library(&s, directory)) {
            search->libraries_read++;
        }
        cp_hash_fnv1a_text(&hash, s.row->name);
        cp_hash_fnv1a_text(&hash, "=");
        cp_hash_fnv1a_text(&hash, s.hash);
        cp_hash_fnv1a_text(&hash, "\n");
    }
    sort_open(&search->open);
    if (search->libraries_read == search->libraries
        && search->problems.count == 0U
        && cp_hash_format(search->symbols_hash, hash)) {
        search->status = CP_SEARCH_COMPLETE;
    }
}
