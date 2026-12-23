#include <string.h>
#include "native.h"
#include "relayout.h"
#include "text.h"

/* The result of one edit in the memory of the process. Each preview reads the
 * edited project again with the same reader and compares it with the project
 * before the edit. */

static bool refuse(CpNative *n, const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    if (n->error.error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&n->error.error, CP_STATUS_INPUT, "invalid_input", reason,
            message, "Nothing was written. See docs/native-previews.md.");
        cp_text_init(&text, n->error.subject, sizeof n->error.subject);
        cp_text_add(&text, subject);
    }
    return false;
}

static bool find_sheet(CpNative *n)
{
    n->file = cp_session_file(cp_session_model(n->session), n->request.sheet);
    return (bool)(n->file != CP_SCHEM_NONE
        || refuse(n, "unknown_sheet", n->request.sheet,
            "The project does not use a sheet file with this name."));
}

/* Read the edited text and compare the two projects. */
static bool read_back(CpNative *n)
{
    const CpSessionEdit edit = {n->request.sheet, n->text, n->length};
    if (!cp_session_edit(n->session, &edit, &n->error)) {
        return false;
    }
    const char *what = cp_native_difference(
        &cp_session_model(n->session)->project,
        &cp_session_edited(n->session)->project, &n->change);
    if (what != NULL) {
        cp_error_set(&n->error.error, CP_STATUS_INTERNAL, "internal",
            "readback_mismatch", "The edit changed more than the request.",
            "Nothing was written. Report this defect with the project.");
        (void)cp_copy(n->error.subject, sizeof n->error.subject, what);
        return false;
    }
    return true;
}

/* Value */

static bool edit_failed(CpNative *n, CpEditStatus found)
{
    const char *reference = n->request.reference;
    switch (found) {
    case CP_EDIT_AMBIGUOUS:
        return refuse(n, "invalid_target", reference,
            "The sheet has more than one symbol or unit with this reference, or the symbol has more than one Value field.");
    case CP_EDIT_MISSING_FIELD:
        return refuse(n, "invalid_target", reference,
            "The part has no Value field.");
    case CP_EDIT_NOT_FOUND:
        return refuse(n, "unknown_reference", reference,
            "The sheet has no part with this reference.");
    default:
        return refuse(n, "sheet_malformed", n->request.sheet,
            "The sheet or the value cannot be used for an edit.");
    }
}

/* Find the field in the first instance of the sheet that has the reference. */
static bool find_value(CpNative *n, const char *text, size_t length,
                       CpEditSpan *span)
{
    const CpReadProject *p = &cp_session_model(n->session)->project;
    CpEditStatus found = CP_EDIT_NOT_FOUND;
    for (size_t i = 0U; i < p->instance_count && found == CP_EDIT_NOT_FOUND;
         ++i) {
        CpSexprStatus problem = CP_SEXPR_OK;
        if (p->instances[i].file == (size_t)n->file) {
            found = cp_sheet_find_value(text, length, p->instances[i].path,
                                        n->request.reference, span, &problem);
        }
    }
    return (bool)(found == CP_EDIT_FOUND || edit_failed(n, found));
}

static bool symbol_has(const CpReadProject *p, size_t symbol, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *reference)
{
    const CpReadRange uses = p->symbols[symbol].uses;
    for (size_t i = 0U; i < uses.count; ++i) {
        if (cp_text_is(p->uses[uses.start + i].reference, reference)) {
            return true;
        }
    }
    return false;
}

/* The value of a power symbol is the name of a net. */
static bool find_symbol(CpNative *n)
{
    const CpReadProject *p = &cp_session_model(n->session)->project;
    const CpReadRange symbols = p->files[n->file].symbols;
    for (size_t i = symbols.start; i < symbols.start + symbols.count; ++i) {
        if (!symbol_has(p, i, n->request.reference)) {
            continue;
        }
        if (n->change.symbol != CP_SCHEM_NONE) {
            return edit_failed(n, CP_EDIT_AMBIGUOUS);
        }
        n->change.symbol = (int)i;
    }
    if (n->change.symbol == CP_SCHEM_NONE) {
        return edit_failed(n, CP_EDIT_NOT_FOUND);
    }
    const CpReadSymbol *s = &p->symbols[n->change.symbol];
    return (bool)((!p->definitions[s->definition].power
                   && n->request.reference[0] != '#')
        || refuse(n, "power_symbol", n->request.reference,
            "The Value of a power symbol is the name of a net, so this edit would change connections."));
}

static bool value_ok(CpNative *n)
{
    const char *value = n->request.value;
    return (bool)((value[0] != '\0'
                   && cp_text_clean(value, CP_NAME_CAP, CP_TEXT_NAME))
        || refuse(n, "invalid_value", n->request.reference,
            "The value must have 1 to 127 bytes of valid UTF-8 without control characters."));
}

bool cp_native_preview_value(CpNative *n)
{
    if (!value_ok(n) || !find_sheet(n) || !find_symbol(n)) {
        return false;
    }
    const CpSessionModel *m = cp_session_model(n->session);
    const CpSessionText *item = &m->files[n->file];
    CpEditSpan span;
    (void)memcpy(n->text, &m->texts[item->start], item->length);
    n->text[item->length] = '\0';
    if (!find_value(n, n->text, item->length, &span)) {
        return false;
    }
    (void)cp_copy(n->old_value, sizeof n->old_value,
                  m->project.symbols[n->change.symbol].value);
    const CpEditStatus done = cp_sheet_replace_value(n->text, sizeof n->text,
        item->length, &span, n->request.value, &n->length);
    if (done != CP_EDIT_FOUND) {
        return edit_failed(n, done);
    }
    if (!read_back(n)) {
        return false;
    }
    const CpReadProject *after = &cp_session_edited(n->session)->project;
    return (bool)(cp_text_is(after->symbols[n->change.symbol].value,
                             n->request.value)
        || refuse(n, "readback_mismatch", n->request.reference,
            "The edited sheet does not have the new value."));
}

/* Block */

static bool put_text(void *context, const char *data, size_t length)
{
    CpNative *n = context;
    if (length > sizeof n->text - 1U - n->length) {
        return cp_schem_limit(&n->error, n->request.sheet);
    }
    (void)memcpy(&n->text[n->length], data, length);
    n->length += length;
    n->text[n->length] = '\0';
    return true;
}

static bool element_moved(const CpMoveElement *e)
{
    return (bool)(e->shift[0].x != 0 || e->shift[0].y != 0
                  || e->shift[1].x != 0 || e->shift[1].y != 0);
}

static void count_block(CpNative *n)
{
    const CpBlocks *b = &n->blocks;
    for (size_t i = 0U; i < b->block_count; ++i) {
        n->counts.blocks += b->blocks[i].locked ? 0U : 1U;
    }
    for (size_t i = 0U; i < n->map.element_count; ++i) {
        const CpMoveElement *e = &n->map.elements[i];
        const bool own = (bool)(b->block[i] != CP_SCHEM_NONE
                                && !b->blocks[b->block[i]].locked);
        n->counts.elements += own ? 1U : 0U;
        n->counts.moved_elements += element_moved(e) ? 1U : 0U;
        n->counts.longer_wires += e->kind == CP_MOVE_WIRE
            && (e->shift[0].x != e->shift[1].x
                || e->shift[0].y != e->shift[1].y) ? 1U : 0U;
        n->counts.parts += own && e->kind == CP_MOVE_SYMBOL
            && cp_block_name(b, i)[0] != '#' ? 1U : 0U;
    }
}

static bool place_block(CpNative *n)
{
    CpSession *s = n->session;
    CpSessionModel *m = &s->models[s->current];
    const CpSessionText *item = &m->files[n->file];
    CpBlocks *b = &n->blocks;
    if (!cp_move_map_read(&n->map, &m->texts[item->start], item->length,
                          n->request.sheet, &n->error)) {
        return false;
    }
    b->project = &m->project;
    b->file = &m->project.files[n->file];
    b->map = &n->map;
    b->error = &n->error;
    if (!cp_blocks_find(b) || !cp_blocks_only(b, n->request.reference)
        || !cp_blocks_space(b) || !cp_blocks_place(b) || !cp_blocks_check(b)) {
        return false;
    }
    count_block(n);
    n->length = 0U;
    return cp_relayout_splice(&n->map, &m->texts[item->start], item->length,
                              put_text, n);
}

bool cp_native_preview_block(CpNative *n)
{
    if (!find_sheet(n)) {
        return false;
    }
    n->change.moved = n->file;
    if (!place_block(n) || !read_back(n)) {
        return false;
    }
    const CpReadProject *after = &cp_session_edited(n->session)->project;
    for (size_t i = 0U; i < n->map.element_count; ++i) {
        if (!cp_relayout_placed(after, &after->files[n->file],
                                &n->map.elements[i])) {
            return refuse(n, "readback_mismatch", n->map.elements[i].uuid,
                "The edited sheet does not have the new place.");
        }
    }
    return true;
}
