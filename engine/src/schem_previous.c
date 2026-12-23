#include "inspect.h"
#include "schem_run.h"
#include "schem_symbol.h"
#include "text.h"

/* The previous revision: its manifest, its local symbols and the definitions
 * that Copperline generated for them. Its files are only read. */

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

/* Manifest */

typedef struct {
    const char *key;
    char *out;
    size_t cap;
    bool optional; /* null for a stock symbol. */
} OldField;

static bool read_old_part(const CpJsonTree *tree, int node, CpSchemOldPart *old)
{
    const OldField fields[] = {
        {"id", old->id, sizeof old->id, false},
        {"manufacturer", old->manufacturer, sizeof old->manufacturer, false},
        {"orderable_id", old->orderable_id, sizeof old->orderable_id, false},
        {"origin", old->origin, sizeof old->origin, false},
        {"library_id", old->library_id, sizeof old->library_id, false},
        {"content_hash", old->content_hash, sizeof old->content_hash, false},
        {"definition_hash", old->definition_hash, sizeof old->definition_hash,
         false},
        {"generated_hash", old->generated_hash, sizeof old->generated_hash,
         true},
        {"miss_basis", old->miss_basis, sizeof old->miss_basis, true}};
    cp_zero_bytes(old, sizeof *old);
    for (size_t i = 0U; i < sizeof fields / sizeof fields[0]; ++i) {
        int at = cp_json_tree_member(tree, node, fields[i].key);
        const CpJsonNode *found = cp_json_tree_node(tree, at);
        if (found != NULL && found->kind == CP_JSON_TOKEN_NULL
            && fields[i].optional) {
            continue;
        }
        if (found == NULL || found->kind != CP_JSON_TOKEN_STRING
            || !cp_copy(fields[i].out, fields[i].cap,
                        cp_json_tree_text(tree, at))) {
            return false;
        }
    }
    return true;
}

/* The lists of the manifest that a later revision needs. */
typedef enum {
    SECTION_OTHER = 0,
    SECTION_SCHEMA = 1,
    SECTION_PARTS = 2,
    SECTION_KEPT = 3,
    SECTION_COUNT = 4
} Section;

typedef struct {
    const char *text;
    CpJsonTree *tree;
    CpSchemOld *old;
    Section section;
    bool seen[SECTION_COUNT];
    size_t counts[SECTION_COUNT];
    size_t depth;
    size_t start;
} OldReader;

static Section section_of(const char *key)
{
    static const char *const names[SECTION_COUNT] = {"", "schema", "parts",
        "kept_symbols"};
    for (size_t i = 1U; i < (size_t)SECTION_COUNT; ++i) {
        if (cp_text_is(key, names[i])) {
            return (Section)i;
        }
    }
    return SECTION_OTHER;
}

/* One part, from its first brace to its last one. */
static bool take_old_part(OldReader *r, size_t end)
{
    CpSchemOld *old = r->old;
    if (r->counts[r->section] >= (size_t)CP_PLAN_MAX_PARTS
        || old->count >= (size_t)CP_SCHEM_MAX_OLD
        || cp_json_tree_parse(r->tree, &r->text[r->start], end - r->start)
            != CP_JSON_TREE_OK) {
        return false;
    }
    CpSchemOldPart *part = &old->parts[old->count];
    if (!read_old_part(r->tree, 0, part)) {
        return false;
    }
    part->unused = (bool)(r->section == SECTION_KEPT);
    r->counts[r->section]++;
    old->count++;
    return true;
}

/* A member of the manifest, or an item of one of its two lists of parts. */
static bool take_value(OldReader *r, const CpJsonToken *token, const char *text)
{
    if (r->depth == 0U) {
        return (bool)(token->kind == CP_JSON_TOKEN_OBJECT_BEGIN);
    }
    if (r->depth == 1U && r->section == SECTION_SCHEMA) {
        return (bool)(token->kind == CP_JSON_TOKEN_STRING && !token->truncated
            && cp_text_is(text, "copperline.schematic-manifest.v1"));
    }
    if (r->section != SECTION_PARTS && r->section != SECTION_KEPT) {
        return true;
    }
    if (r->depth == 1U) {
        return (bool)(token->kind == CP_JSON_TOKEN_ARRAY_BEGIN);
    }
    if (r->depth == 2U) {
        r->start = token->offset;
        return (bool)(token->kind == CP_JSON_TOKEN_OBJECT_BEGIN);
    }
    return true;
}

static bool take_key(OldReader *r, const CpJsonToken *token, const char *text)
{
    if (r->depth != 1U) {
        return true;
    }
    r->section = token->truncated ? SECTION_OTHER : section_of(text);
    bool twice = (bool)(r->section != SECTION_OTHER && r->seen[r->section]);
    r->seen[r->section] = true;
    return (bool)!twice;
}

static bool take_token(OldReader *r, const CpJsonToken *token, const char *text)
{
    if (token->has_nul) {
        return false;
    }
    if (token->kind == CP_JSON_TOKEN_KEY) {
        return take_key(r, token, text);
    }
    if (token->kind == CP_JSON_TOKEN_OBJECT_END
        || token->kind == CP_JSON_TOKEN_ARRAY_END) {
        r->depth--;
        return (bool)(r->depth != 2U
            || (r->section != SECTION_PARTS && r->section != SECTION_KEPT)
            || take_old_part(r, token->offset + token->length));
    }
    if (!take_value(r, token, text)) {
        return false;
    }
    if (token->kind == CP_JSON_TOKEN_OBJECT_BEGIN
        || token->kind == CP_JSON_TOKEN_ARRAY_BEGIN) {
        r->depth++;
    }
    return true;
}

/* A manifest can be larger than one tree. The scanner reads all of it, and the
 * tree has one part at a time. */
bool cp_schem_old_load(const char *text, size_t length, CpJsonTree *tree,
                       CpSchemOld *old)
{
    CpJsonScanner scanner;
    char word[48];
    if (text == NULL || tree == NULL || old == NULL) {
        return false;
    }
    OldReader r = {text, tree, old, SECTION_OTHER, {false}, {0U}, 0U, 0U};
    old->count = 0U;
    CpJsonScanStatus status = cp_json_scan_init(&scanner, text, length, NULL);
    for (size_t i = 0U; i <= (size_t)CP_JSON_SCAN_TOKEN_CAP
                        && status == CP_JSON_SCAN_OK; ++i) {
        CpJsonToken token;
        status = cp_json_scan_next(&scanner, &token, word, sizeof word);
        if (status == CP_JSON_SCAN_OK && !take_token(&r, &token, word)) {
            return false;
        }
    }
    return (bool)(status == CP_JSON_SCAN_DONE && r.seen[SECTION_SCHEMA]
                  && r.seen[SECTION_PARTS] && r.seen[SECTION_KEPT]);
}

static bool local_id(const CpSchemPart *part, char out[CP_SCHEM_ID_CAP])
{
    char name[CP_LIB_ID_CAP];
    CpText id;
    cp_text_init(&id, out, (size_t)CP_SCHEM_ID_CAP);
    cp_text_add(&id, cp_symbol_local_nickname());
    cp_text_char(&id, ':');
    if (!cp_symbol_local_name(part->orderable_id, name)) {
        return false;
    }
    cp_text_add(&id, name);
    return (bool)!id.failed;
}

/* A corrected manufacturer text does not hide the earlier local symbol: the
 * new part takes the same place in the project library. */
CpSchemOldPart *cp_schem_old_find(CpSchemOld *old, const CpSchemPart *part)
{
    char id[CP_SCHEM_ID_CAP] = {0};
    CpSchemOldPart *found = NULL;
    bool named = local_id(part, id);
    for (size_t i = 0U; i < old->count; ++i) {
        CpSchemOldPart *item = &old->parts[i];
        if (cp_text_is(item->manufacturer, part->manufacturer)
            && cp_text_is(item->orderable_id, part->orderable_id)) {
            found = item;
            break;
        }
        if (named && found == NULL && !item->matched
            && cp_text_is(item->library_id, id)) {
            found = item;
        }
    }
    if (found != NULL) {
        found->matched = true;
    }
    return found;
}

/* Libraries */

static bool read_library(CpSchemRun *run, const char *name, size_t *length)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, run->previous, name)
        && cp_project_read_bounded(run->previous, path, run->work.text,
                                   (size_t)CP_KLIB_MAX_BYTES, length)
            == CP_READ_OK);
}

bool cp_schem_old_library(CpSchemRun *run, size_t *length)
{
    return (bool)(run != NULL && length != NULL
                  && read_library(run, cp_symbol_local_file(), length));
}

/* Find the symbol of this library identifier in work.text. */
static bool find_symbol(CpSchemRun *run, const char *library_id, size_t length)
{
    CpKlibSymbol *symbol = &run->work.symbol;
    size_t skip = 0U;
    while (library_id[skip] != '\0' && library_id[skip] != ':') {
        skip++;
    }
    if (library_id[skip] == '\0') {
        return false;
    }
    CpKlibStatus status =
        cp_klib_reader_init(&run->work.reader, run->work.text, length);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_SYMBOLS && status == CP_KLIB_OK;
         ++i) {
        status = cp_klib_reader_next(&run->work.reader, symbol);
        if (status == CP_KLIB_OK
            && cp_text_is(symbol->name, &library_id[skip + 1U])) {
            return (bool)(symbol->extends[0] == '\0');
        }
    }
    return false;
}

/* Copy the symbol to the definitions of the design. An editor or Git on Windows
 * can change the line ends of the library. That is not an edit of a symbol, so
 * each line end becomes one line feed. The reader refuses one in a string. */
static CpSchemSpan copy_symbol(CpSchemRun *run, const char *file,
                               const char *library_id)
{
    CpSchemSpan span = {0U, 0U};
    CpSchematic *d = &run->design;
    size_t length = 0U;
    if (!read_library(run, file, &length)
        || !find_symbol(run, library_id, length)) {
        return span;
    }
    CpText out;
    cp_text_init(&out, &d->definitions[d->definition_used],
                 (size_t)CP_SCHEM_DEFINITION_CAP - d->definition_used);
    for (size_t i = run->work.symbol.start; i < run->work.symbol.end; ++i) {
        char c = run->work.text[i];
        bool pair = (bool)(c == '\r' && run->work.text[i + 1U] == '\n');
        if (!pair) {
            cp_text_char(&out, (char)(c == '\r' ? '\n' : c));
        }
    }
    if (!out.failed) {
        span.start = d->definition_used;
        span.length = out.len;
        d->definition_used += out.len + 1U;
    }
    return span;
}

static bool span_hash(const CpSchematic *d, const CpSchemSpan *span,
                      char out[32])
{
    return (bool)(span->length > 0U
        && cp_symbol_token_hash(&d->definitions[span->start], span->length,
                                out));
}

CpSchemSpan cp_schem_old_generated(CpSchemRun *run, const CpSchemOldPart *old)
{
    const CpSchemSpan none = {0U, 0U};
    char hash[32] = {0};
    size_t used = run->design.definition_used;
    CpSchemSpan span =
        copy_symbol(run, cp_symbol_generated_file(), old->library_id);
    if (span_hash(&run->design, &span, hash)
        && cp_text_is(hash, old->generated_hash)) {
        return span;
    }
    run->design.definition_used = used;
    return none;
}

/* Description of one change */

/* The definition that the option replace gives. */
static CpSchemSpan make_replacement(CpSchemRun *run, size_t index)
{
    CpSchemSpan none = {0U, 0U};
    CpSchemError ignored;
    CpSchemPart *part = &run->design.parts[index];
    cp_zero_bytes(&ignored, sizeof ignored);
    if (cp_text_is(part->outcome, "confirmed_miss")) {
        return cp_symbol_generate(&run->design, index, &ignored)
            ? part->local : none;
    }
    return cp_symbol_embed_stock(&run->design, index,
                                 run->toolchain.library_root, &run->work,
                                 &ignored) ? part->embedded : none;
}

static void compare_spans(CpSchemRun *run, const CpSchemSpan *before,
                          const CpSchemSpan *after, CpSymbolDifferences *out)
{
    const char *text = run->design.definitions;
    const CpSymbolText left = {&text[before->start], before->length};
    const CpSymbolText right = {&text[after->start], after->length};
    if (!cp_symbol_differences(&left, &right, &run->diff, out)) {
        /* The hashes in the report still show the difference. */
        out->count++;
        out->complete = false;
    }
}

static void describe_replacement(CpSchemRun *run, CpSchemSymbolReview *review,
                                 const CpSchemSpan *current, size_t index)
{
    CpSchematic *d = &run->design;
    CpSchemPart *part = &d->parts[index];
    const CpSchemPart before = *part;
    size_t pins = d->symbol_pin_count;
    CpSchemSpan made = make_replacement(run, index);
    if (made.length > 0U) {
        (void)span_hash(d, &made, review->replacement_hash);
        put(review->replacement_id, sizeof review->replacement_id,
            part->library_id);
        review->replacement_known = (bool)(current->length > 0U);
        if (review->replacement_known) {
            compare_spans(run, current, &made, &review->difference);
        }
    }
    *part = before;
    d->symbol_pin_count = pins;
}

#ifdef COPPERLINE_TEST_FAULTS
/* The later steps read another directory, as after a change of the files. The
 * path is canonical, as that of --previous, because the reader compares it with
 * the path of the opened file. Without one, each later read fails. */
static void use_other_previous(CpSchemRun *run)
{
    char other[CP_PATH_CAP] = {0};
    if (cp_platform_env_get("COPPERLINE_TEST_OTHER_PREVIOUS", other,
                            sizeof other) == CP_ENV_OK
        && !cp_platform_canonical(run->previous, other)) {
        run->previous[0] = '\0';
    }
}
#endif

bool cp_schem_describe(CpSchemRun *run, const CpSchemOldPart *old, int index)
{
    if (run == NULL || old == NULL) {
        return false;
    }
    CpSchemChanges *list = &run->changes;
    if (list->symbol_count >= (size_t)CP_SCHEM_MAX_OLD) {
        return cp_schem_limit(&run->error, old->id);
    }
    CpSchemSymbolReview *review = &list->symbols[list->symbol_count];
    list->symbol_count++;
    cp_zero_bytes(review, sizeof *review);
    size_t used = run->design.definition_used;
    put(review->part, sizeof review->part,
        index < 0 ? old->id : run->design.parts[index].id);
    put(review->library_id, sizeof review->library_id, old->library_id);
    put(review->generated_hash, sizeof review->generated_hash,
        old->generated_hash);
    CpSchemSpan current =
        copy_symbol(run, cp_symbol_local_file(), old->library_id);
    CpSchemSpan generated = cp_schem_old_generated(run, old);
    if (span_hash(&run->design, &current, review->current_hash)) {
        review->edited = (bool)!cp_text_is(review->current_hash,
                                           old->generated_hash);
        review->edit_known = (bool)(!review->edited || generated.length > 0U);
        review->edit.complete = (bool)!review->edited;
        if (generated.length > 0U) {
            compare_spans(run, &generated, &current, &review->edit);
        }
    }
    if (index >= 0) {
        describe_replacement(run, review, &current, (size_t)index);
    }
    run->design.definition_used = used;
#ifdef COPPERLINE_TEST_FAULTS
    use_other_previous(run);
#endif
    return true;
}

/* Symbols without a part */

bool cp_schem_keep_unused(CpSchemRun *run, const CpSchemOldPart *old,
                          const CpSchemSymbolReview *reviewed)
{
    if (run == NULL || old == NULL) {
        return false;
    }
    CpSchematic *d = &run->design;
    if (d->kept_count >= (size_t)CP_PLAN_MAX_PARTS) {
        return cp_schem_limit(&run->error, old->id);
    }
    CpSchemKeptSymbol *k = &d->kept[d->kept_count];
    cp_zero_bytes(k, sizeof *k);
    k->local = copy_symbol(run, cp_symbol_local_file(), old->library_id);
    if (!span_hash(d, &k->local, k->definition_hash)) {
        return false;
    }
    if (reviewed != NULL
        && !cp_text_is(k->definition_hash, reviewed->current_hash)) {
        return cp_schem_refuse(&run->error, "stale_review", old->id,
            "The local symbol changed during the operation.");
    }
    k->generated = cp_schem_old_generated(run, old);
    k->hand_edited = (bool)!cp_text_is(k->definition_hash,
                                       old->generated_hash);
    put(k->id, sizeof k->id, old->id);
    put(k->manufacturer, sizeof k->manufacturer, old->manufacturer);
    put(k->orderable_id, sizeof k->orderable_id, old->orderable_id);
    put(k->library_id, sizeof k->library_id, old->library_id);
    put(k->content_hash, sizeof k->content_hash, old->content_hash);
    put(k->generated_hash, sizeof k->generated_hash, old->generated_hash);
    put(k->miss_basis, sizeof k->miss_basis, old->miss_basis);
    d->kept_count++;
    return true;
}
