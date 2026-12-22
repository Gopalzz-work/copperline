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

static bool read_old_parts(const CpJsonTree *tree, const char *key, bool unused,
                           CpSchemOld *old)
{
    const CpJsonNode *parts =
        cp_json_tree_node(tree, cp_json_tree_member(tree, 0, key));
    if (parts == NULL || parts->kind != CP_JSON_TOKEN_ARRAY_BEGIN
        || parts->count > (size_t)CP_PLAN_MAX_PARTS) {
        return false;
    }
    int child = parts->first;
    for (size_t i = 0U; i < parts->count && child >= 0; ++i) {
        CpSchemOldPart *part = &old->parts[old->count];
        if (!read_old_part(tree, child, part)) {
            return false;
        }
        part->unused = unused;
        old->count++;
        child = cp_json_tree_node(tree, child)->next;
    }
    return true;
}

bool cp_schem_old_load(const char *text, size_t length, CpJsonTree *tree,
                       CpSchemOld *old)
{
    if (text == NULL || tree == NULL || old == NULL
        || cp_json_tree_parse(tree, text, length) != CP_JSON_TREE_OK) {
        return false;
    }
    old->count = 0U;
    int schema = cp_json_tree_member(tree, 0, "schema");
    const CpJsonNode *node = cp_json_tree_node(tree, schema);
    return (bool)(node != NULL && node->kind == CP_JSON_TOKEN_STRING
        && cp_text_is(cp_json_tree_text(tree, schema),
                      "copperline.schematic-manifest.v1")
        && read_old_parts(tree, "parts", false, old)
        && read_old_parts(tree, "kept_symbols", true, old));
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

/* Copy the symbol to the definitions of the design. */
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
        if (run->work.text[i] != '\r') {
            cp_text_char(&out, run->work.text[i]);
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
    out->stored = 0U;
    out->count = 0U;
    if (before->length > 0U && after->length > 0U
        && !cp_symbol_differences(&left, &right, &run->diff, out)) {
        /* The hashes in the report still show the difference. */
        out->count++;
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
        compare_spans(run, current, &made, &review->difference);
    }
    *part = before;
    d->symbol_pin_count = pins;
}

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
        compare_spans(run, &generated, &current, &review->edit);
    }
    if (index >= 0) {
        describe_replacement(run, review, &current, (size_t)index);
    }
    run->design.definition_used = used;
    return true;
}

/* Symbols without a part */

bool cp_schem_keep_unused(CpSchemRun *run, const CpSchemOldPart *old)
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
