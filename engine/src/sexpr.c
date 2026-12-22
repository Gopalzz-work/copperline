#include "sexpr.h"
#include "status.h"
#include "text.h"

typedef enum {
    SP_EOF = 0,
    SP_LPAREN = 1,
    SP_RPAREN = 2,
    SP_ATOM = 3,
    SP_STRING = 4
} SpKind;

typedef struct {
    SpKind kind;
    size_t start;
    size_t len;
} SpToken;

typedef enum {
    SP_POWER_NONE = 0,
    SP_POWER_NET = 1,
    SP_POWER_FLAG = 2
} SpPowerKind;

typedef struct {
    char name[CP_SHEET_ID_CAP];
    unsigned char kind;
} SpPowerDef;

enum { SP_MAX_POWER_DEFS = CP_MAX_PARTS };

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    size_t tokens;
    size_t max_tokens;
    unsigned depth;
    CpSexprStatus error;
    SpPowerDef *power_defs;
    size_t power_def_count;
    size_t power_def_cap;
    bool collect_defs;
} Sp;

typedef struct {
    const char *name;
    char *out;
    size_t cap;
    CpTextRule rule;
} PropTarget;

enum {
    SG_OTHER = 0,
    SG_PATH = 1,
    SG_PAGE = 2,
    SG_REFERENCE = 3,
    SG_UNIT = 4,
    SG_MAX_DEPTH = 15
};

typedef struct {
    unsigned depth;
    unsigned char kind[SG_MAX_DEPTH + 1U];
    bool await[SG_MAX_DEPTH + 1U];
    bool path_match;
    bool have_match;
    unsigned path_depth;
    char current_path[CP_INSTANCE_CAP];
    char page[16];
    char fallback[16];
} InstState;

typedef struct {
    ParsedPart part;
    char instance_ref[CP_TEXT_CAP];
    unsigned instance_unit;
    bool bound;
} SymbolBuild;

typedef struct {
    unsigned version;
    char uuid[CP_UUID_CAP];
    bool got_version;
    bool got_uuid;
} HeaderState;

static void sp_skip_ws(Sp *p)
{
    for (size_t i = p->pos; i < p->len; ++i) {
        char c = p->text[i];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            p->pos = i;
            return;
        }
    }
    p->pos = p->len;
}

static bool sp_escape_ok(const Sp *p, size_t pos)
{
    if (pos + 1U >= p->len) {
        return false;
    }
    char e = p->text[pos + 1U];
    return (bool)(e == '"' || e == '\\' || e == 'n' || e == 'r' || e == 't');
}

static bool sp_string_end(Sp *p, SpToken *token, size_t pos)
{
    token->len = pos - token->start;
    if (!cp_utf8_valid(p->text + token->start, token->len)) {
        return false;
    }
    p->pos = pos + 1U;
    return true;
}

static bool sp_string_step_ok(const Sp *p, size_t *pos)
{
    char c = p->text[*pos];
    /* KiCad writes a tab in a text without an escape. */
    if ((unsigned char)c < 32U && c != '\t') {
        return false;
    }
    if (c == '\\') {
        if (!sp_escape_ok(p, *pos)) {
            return false;
        }
        (*pos)++;
    }
    return true;
}

static bool sp_scan_string(Sp *p, SpToken *token)
{
    size_t pos = p->pos + 1U;
    token->start = pos;
    for (; pos < p->len; ++pos) {
        if (p->text[pos] == '"') {
            return sp_string_end(p, token, pos);
        }
        if (!sp_string_step_ok(p, &pos)) {
            return false;
        }
    }
    return false;
}

static bool sp_scan_atom(Sp *p, SpToken *token)
{
    size_t start = p->pos;
    size_t pos = start;
    for (; pos < p->len; ++pos) {
        char c = p->text[pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '(' || c == ')') {
            break;
        }
        if ((unsigned char)c < 33U || (unsigned char)c > 126U || c == '"') {
            return false;
        }
    }
    if (pos == start) {
        return false;
    }
    token->start = start;
    token->len = pos - start;
    p->pos = pos;
    return true;
}

static bool sp_next_string(Sp *p, SpToken *token)
{
    token->kind = SP_STRING;
    if (!sp_scan_string(p, token)) {
        if (p->error == CP_SEXPR_OK) {
            p->error = CP_SEXPR_MALFORMED;
        }
        return false;
    }
    return true;
}

static bool sp_next_delim(Sp *p, SpToken *token, char c)
{
    if (c == '(') {
        if (p->depth >= CP_MAX_SEXPR_DEPTH) {
            p->error = CP_SEXPR_DEPTH;
            return false;
        }
        p->depth++;
        p->pos++;
        token->kind = SP_LPAREN;
        return true;
    }
    if (p->depth == 0U) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    p->depth--;
    p->pos++;
    token->kind = SP_RPAREN;
    return true;
}

static bool sp_next(Sp *p, SpToken *token)
{
    if (p->error != CP_SEXPR_OK) {
        return false;
    }
    sp_skip_ws(p);
    if (p->pos >= p->len) {
        token->kind = SP_EOF;
        token->start = p->pos;
        token->len = 0U;
        return true;
    }
    if (p->tokens >= p->max_tokens) {
        p->error = CP_SEXPR_TOKENS;
        return false;
    }
    p->tokens++;
    char c = p->text[p->pos];
    if (c == '(' || c == ')') {
        return sp_next_delim(p, token, c);
    }
    if (c == '"') {
        return sp_next_string(p, token);
    }
    token->kind = SP_ATOM;
    if (!sp_scan_atom(p, token)) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    return true;
}

static bool sp_atom_is(const Sp *p, const SpToken *token, const char *word)
{
    if (token->kind != SP_ATOM) {
        return false;
    }
    size_t i = 0U;
    while (i < token->len && word[i] != '\0') {
        if (p->text[token->start + i] != word[i]) {
            return false;
        }
        i++;
    }
    return (bool)(word[i] == '\0' && i == token->len);
}

static bool sp_escape_value(char e, char *out)
{
    if (e == '"') {
        *out = '"';
        return true;
    }
    if (e == '\\') {
        *out = '\\';
        return true;
    }
    if (e == 'n') {
        *out = '\n';
        return true;
    }
    if (e == 'r') {
        *out = '\r';
        return true;
    }
    if (e == 't') {
        *out = '\t';
        return true;
    }
    return false;
}

/* Decode one character. Return false for an escape that KiCad does not use. */
static bool sp_text_char(const char *text, size_t *index, size_t end, char *out)
{
    *out = text[*index];
    if (*out != '\\') {
        return true;
    }
    (*index)++;
    return (bool)(*index < end && sp_escape_value(text[*index], out));
}

static CpSexprStatus sp_decode(const char *text, const SpToken *token, char *out,
                               size_t cap)
{
    size_t used = 0U;
    size_t end = token->start + token->len;
    for (size_t i = token->start; i < end; ++i) {
        if (used + 1U >= cap) {
            out[0] = '\0';
            return CP_SEXPR_LIMIT;
        }
        if (!sp_text_char(text, &i, end, &out[used])) {
            out[0] = '\0';
            return CP_SEXPR_FIELD;
        }
        used++;
    }
    out[used] = '\0';
    return CP_SEXPR_OK;
}

static bool sp_token_read(Sp *p, const SpToken *token, char *out, size_t cap,
                          CpTextRule rule)
{
    if (token->kind != SP_STRING || out == NULL || cap == 0U) {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    CpSexprStatus status = sp_decode(p->text, token, out, cap);
    if (status == CP_SEXPR_OK && !cp_text_clean(out, cap, rule)) {
        status = CP_SEXPR_FIELD;
    }
    if (status != CP_SEXPR_OK) {
        p->error = status;
        return false;
    }
    return true;
}

static bool sp_token_text(Sp *p, const SpToken *token, char *out, size_t cap)
{
    return sp_token_read(p, token, out, cap, CP_TEXT_NAME);
}

/* Compare the decoded text. A property name can have any length. */
static bool sp_token_equals(const Sp *p, const SpToken *token, const char *word)
{
    size_t used = 0U;
    size_t end = token->start + token->len;
    for (size_t i = token->start; i < end; ++i) {
        char c = '\0';
        if (!sp_text_char(p->text, &i, end, &c) || c == '\0' || c != word[used]) {
            return false;
        }
        used++;
    }
    return (bool)(word[used] == '\0');
}

static bool sp_token_uint(Sp *p, const SpToken *token, unsigned *value)
{
    if (token->kind != SP_ATOM || token->len == 0U || token->len > 9U) {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    unsigned result = 0U;
    for (size_t i = 0U; i < token->len; ++i) {
        char c = p->text[token->start + i];
        if (c < '0' || c > '9') {
            p->error = CP_SEXPR_FIELD;
            return false;
        }
        result = result * 10U + (unsigned)(c - '0');
    }
    *value = result;
    return true;
}

static bool sp_read_keyword(Sp *p, char out[64])
{
    SpToken token;
    if (!sp_next(p, &token) || token.kind != SP_ATOM || token.len == 0U || token.len >= 64U) {
        if (p->error == CP_SEXPR_OK) {
            p->error = CP_SEXPR_MALFORMED;
        }
        return false;
    }
    for (size_t i = 0U; i < token.len; ++i) {
        out[i] = p->text[token.start + i];
    }
    out[token.len] = '\0';
    return true;
}

static bool sp_expect_close(Sp *p)
{
    SpToken token;
    if (!sp_next(p, &token)) {
        return false;
    }
    if (token.kind != SP_RPAREN) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    return true;
}

static int skip_step(Sp *p, unsigned *nested, const SpToken *token)
{
    if (token->kind == SP_EOF) {
        p->error = CP_SEXPR_MALFORMED;
        return -1;
    }
    if (token->kind == SP_LPAREN) {
        (*nested)++;
        return 0;
    }
    if (token->kind == SP_RPAREN) {
        if (*nested == 0U) {
            return 1;
        }
        (*nested)--;
    }
    return 0;
}

static bool skip_to_group_end(Sp *p)
{
    unsigned nested = 0U;
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        int result = skip_step(p, &nested, &token);
        if (result < 0) {
            return false;
        }
        if (result > 0) {
            return true;
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static bool property_value(Sp *p, PropTarget *targets, size_t count,
                           const SpToken *name, const SpToken *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < count; ++i) {
        if (sp_token_equals(p, name, targets[i].name)) {
            return sp_token_read(p, value, targets[i].out, targets[i].cap,
                                 targets[i].rule);
        }
    }
    return true;
}

static bool parse_property(Sp *p, PropTarget *targets, size_t count)
{
    SpToken name;
    SpToken token;
    if (!sp_next(p, &name) || name.kind != SP_STRING
        || !sp_next(p, &token) || token.kind != SP_STRING) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    if (!property_value(p, targets, count, &name, &token)) {
        return false;
    }
    return skip_to_group_end(p);
}

static bool parse_string_group(Sp *p, char *out, size_t cap)
{
    SpToken token;
    if (!sp_next(p, &token) || token.kind != SP_STRING) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    if (!sp_token_text(p, &token, out, cap)) {
        return false;
    }
    return sp_expect_close(p);
}

static bool parse_uint_group(Sp *p, unsigned *out)
{
    SpToken token;
    if (!sp_next(p, &token) || token.kind != SP_ATOM) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    if (!sp_token_uint(p, &token, out)) {
        return false;
    }
    return sp_expect_close(p);
}

static void inst_init(InstState *state)
{
    state->depth = 1U;
    state->kind[1] = SG_OTHER;
    state->await[1] = true;
    state->path_match = false;
    state->have_match = false;
    state->path_depth = 0U;
    state->current_path[0] = '\0';
    state->page[0] = '\0';
    state->fallback[0] = '\0';
}

static bool inst_keyword_sheet(InstState *state, const Sp *p, const SpToken *token)
{
    unsigned depth = state->depth;
    if (!state->await[depth]) {
        return false;
    }
    state->await[depth] = false;
    if (token->kind != SP_ATOM) {
        return true;
    }
    if (sp_atom_is(p, token, "path")) {
        state->kind[depth] = SG_PATH;
    } else if (sp_atom_is(p, token, "page")) {
        state->kind[depth] = SG_PAGE;
    }
    return true;
}

static int inst_step_path(InstState *state, Sp *p, const SpToken *token,
                          const char *prefix)
{
    unsigned depth = state->depth;
    if (!sp_token_text(p, token, state->current_path, sizeof state->current_path)) {
        return -1;
    }
    state->path_match = cp_text_is(state->current_path, prefix);
    state->path_depth = state->path_match ? depth : 0U;
    return 0;
}

static int inst_step_page(InstState *state, Sp *p, const SpToken *token)
{
    char value[16];
    if (!sp_token_text(p, token, value, sizeof value)) {
        return -1;
    }
    if (state->path_match) {
        if (!cp_copy(state->page, sizeof state->page, value)) {
            return -1;
        }
        state->have_match = true;
        return 0;
    }
    if (state->fallback[0] == '\0'
        && !cp_copy(state->fallback, sizeof state->fallback, value)) {
        return -1;
    }
    return 0;
}

static int inst_step_sheet_key(InstState *state, Sp *p, const SpToken *token,
                               const char *parent_prefix)
{
    if (inst_keyword_sheet(state, p, token)) {
        return 0;
    }
    unsigned depth = state->depth;
    if (token->kind == SP_STRING && state->kind[depth] == SG_PATH) {
        return inst_step_path(state, p, token, parent_prefix);
    }
    if (token->kind == SP_STRING && state->kind[depth] == SG_PAGE) {
        return inst_step_page(state, p, token);
    }
    return 0;
}

static int inst_step_close(InstState *state)
{
    if (state->depth == 0U) {
        return -1;
    }
    state->depth--;
    if (state->path_depth > 0U && state->depth < state->path_depth) {
        state->path_match = false;
        state->path_depth = 0U;
    }
    return state->depth == 0U ? 1 : 0;
}

static int inst_step_sheet(Sp *p, InstState *state, const SpToken *token,
                           const char *parent_prefix)
{
    if (token->kind == SP_RPAREN) {
        return inst_step_close(state);
    }
    if (token->kind == SP_LPAREN) {
        if (state->depth >= SG_MAX_DEPTH) {
            p->error = CP_SEXPR_DEPTH;
            return -1;
        }
        state->depth++;
        state->kind[state->depth] = SG_OTHER;
        state->await[state->depth] = true;
        return 0;
    }
    if (state->await[state->depth] || token->kind == SP_ATOM
        || token->kind == SP_STRING) {
        return inst_step_sheet_key(state, p, token, parent_prefix);
    }
    return 0;
}

static bool inst_fail(Sp *p)
{
    if (p->error == CP_SEXPR_OK) {
        p->error = CP_SEXPR_MALFORMED;
    }
    return false;
}

static bool inst_finish_sheet(const InstState *state, char page[16])
{
    const char *value = state->have_match ? state->page : state->fallback;
    if (value[0] == '\0') {
        return true;
    }
    return cp_copy(page, 16U, value);
}

static bool parse_sheet_instances(Sp *p, const char *parent_prefix, char page[16])
{
    InstState state = {0};
    inst_init(&state);
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_EOF) {
            return inst_fail(p);
        }
        int result = inst_step_sheet(p, &state, &token, parent_prefix);
        if (result < 0) {
            return inst_fail(p);
        }
        if (result > 0) {
            return inst_finish_sheet(&state, page);
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static bool inst_keyword_symbol(InstState *state, const Sp *p, const SpToken *token)
{
    unsigned depth = state->depth;
    if (!state->await[depth]) {
        return false;
    }
    state->await[depth] = false;
    if (token->kind != SP_ATOM) {
        return true;
    }
    if (sp_atom_is(p, token, "path")) {
        state->kind[depth] = SG_PATH;
    } else if (sp_atom_is(p, token, "reference")) {
        state->kind[depth] = SG_REFERENCE;
    } else if (sp_atom_is(p, token, "unit")) {
        state->kind[depth] = SG_UNIT;
    }
    return true;
}

static int inst_step_reference(SymbolBuild *build, InstState *state, Sp *p,
                               const SpToken *token)
{
    if (!state->path_match) {
        return 0;
    }
    if (!sp_token_text(p, token, build->instance_ref, sizeof build->instance_ref)) {
        return -1;
    }
    build->bound = true;
    return 0;
}

static int inst_step_unit(SymbolBuild *build, InstState *state, Sp *p,
                          const SpToken *token)
{
    unsigned value = 0U;
    if (!state->path_match) {
        return 0;
    }
    if (!sp_token_uint(p, token, &value)) {
        return -1;
    }
    if (value > 0U) {
        build->instance_unit = value;
    }
    return 0;
}

static int inst_step_symbol_key(SymbolBuild *build, InstState *state,
                                Sp *p, const SpToken *token, const char *prefix)
{
    if (inst_keyword_symbol(state, p, token)) {
        return 0;
    }
    unsigned depth = state->depth;
    if (token->kind == SP_STRING && state->kind[depth] == SG_PATH) {
        return inst_step_path(state, p, token, prefix);
    }
    if (token->kind == SP_STRING && state->kind[depth] == SG_REFERENCE) {
        return inst_step_reference(build, state, p, token);
    }
    if (token->kind == SP_ATOM && state->kind[depth] == SG_UNIT) {
        return inst_step_unit(build, state, p, token);
    }
    return 0;
}

static int inst_step_symbol(Sp *p, SymbolBuild *build, InstState *state,
                            const SpToken *token, const char *prefix)
{
    if (token->kind == SP_RPAREN) {
        return inst_step_close(state);
    }
    if (token->kind == SP_LPAREN) {
        if (state->depth >= SG_MAX_DEPTH) {
            p->error = CP_SEXPR_DEPTH;
            return -1;
        }
        state->depth++;
        state->kind[state->depth] = SG_OTHER;
        state->await[state->depth] = true;
        return 0;
    }
    return inst_step_symbol_key(build, state, p, token, prefix);
}

static bool parse_symbol_instances(Sp *p, const char *prefix, SymbolBuild *build)
{
    InstState state = {0};
    inst_init(&state);
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_EOF) {
            return inst_fail(p);
        }
        int result = inst_step_symbol(p, build, &state, &token, prefix);
        if (result < 0) {
            return inst_fail(p);
        }
        if (result > 0) {
            return true;
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static bool add_child_result(Sp *p, SheetParseResult *out, const ParsedChildSheet *child)
{
    if (out->child_count >= out->child_cap) {
        p->error = CP_SEXPR_LIMIT;
        return false;
    }
    if (!cp_copy(out->children[out->child_count].name, CP_TEXT_CAP, child->name)
        || !cp_copy(out->children[out->child_count].file, CP_SHEET_FILE_CAP, child->file)
        || !cp_copy(out->children[out->child_count].uuid, CP_UUID_CAP, child->uuid)
        || !cp_copy(out->children[out->child_count].page, 16U, child->page)) {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    out->child_count++;
    return true;
}

static bool add_part_result(Sp *p, SheetParseResult *out, const ParsedPart *part)
{
    if (out->part_count >= out->part_cap) {
        p->error = CP_SEXPR_LIMIT;
        return false;
    }
    ParsedPart *dst = &out->parts[out->part_count];
    if (!cp_copy(dst->reference, CP_TEXT_CAP, part->reference)
        || !cp_copy(dst->value, CP_TEXT_CAP, part->value)
        || !cp_copy(dst->library_id, CP_SHEET_ID_CAP, part->library_id)
        || !cp_copy(dst->footprint, CP_FOOTPRINT_CAP, part->footprint)
        || !cp_copy(dst->uuid, CP_UUID_CAP, part->uuid)) {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    dst->unit = part->unit;
    out->part_count++;
    return true;
}

static bool add_label_result(Sp *p, SheetParseResult *out, CpLabelKind kind,
                             const char *name)
{
    if (out->label_count >= out->label_cap) {
        p->error = CP_SEXPR_LIMIT;
        return false;
    }
    if (!cp_text_is_name(name) || !cp_copy(out->labels[out->label_count].name,
                                        CP_TEXT_CAP, name)) {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    out->labels[out->label_count].kind = kind;
    out->label_count++;
    return true;
}

static bool finish_child(Sp *p, const ParsedChildSheet *child, SheetParseResult *out)
{
    if (child->name[0] == '\0' || child->file[0] == '\0'
        || child->uuid[0] == '\0') {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    return add_child_result(p, out, child);
}

static bool handle_sheet_child(Sp *p, const char *parent_prefix, ParsedChildSheet *child)
{
    char keyword[64];
    if (!sp_read_keyword(p, keyword)) {
        return false;
    }
    if (cp_text_is(keyword, "property")) {
        PropTarget targets[2] = {
            {"Sheetname", child->name, CP_TEXT_CAP, CP_TEXT_NAME},
            {"Sheetfile", child->file, CP_SHEET_FILE_CAP, CP_TEXT_NAME}
        };
        return parse_property(p, targets, 2U);
    }
    if (cp_text_is(keyword, "uuid")) {
        return parse_string_group(p, child->uuid, CP_UUID_CAP);
    }
    if (cp_text_is(keyword, "instances")) {
        return parse_sheet_instances(p, parent_prefix, child->page);
    }
    return skip_to_group_end(p);
}

static bool parse_sheet_block(Sp *p, const char *parent_prefix, SheetParseResult *out)
{
    ParsedChildSheet child = {.name = {0}, .file = {0}, .uuid = {0}, .page = {0}};
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_EOF) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (token.kind == SP_RPAREN) {
            return finish_child(p, &child, out);
        }
        if (token.kind != SP_LPAREN) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (!handle_sheet_child(p, parent_prefix, &child)) {
            return false;
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static unsigned power_kind_lookup(const Sp *p, const char *lib_id)
{
    if (p->power_defs == NULL) {
        return SP_POWER_NONE;
    }
    for (size_t i = 0U; i < p->power_def_count; ++i) {
        if (cp_text_is(p->power_defs[i].name, lib_id)) {
            return p->power_defs[i].kind;
        }
    }
    return SP_POWER_NONE;
}

static void record_power_def(Sp *p, const char *name, bool has_power_attr,
                             bool has_power_in)
{
    if (!p->collect_defs) {
        return;
    }
    unsigned kind = SP_POWER_NONE;
    if (cp_text_is(name, "power:PWR_FLAG")
        || (has_power_attr && !has_power_in)) {
        kind = SP_POWER_FLAG;
    } else if (has_power_attr && has_power_in) {
        kind = SP_POWER_NET;
    }
    if (kind == SP_POWER_NONE) {
        return;
    }
    if (p->power_defs == NULL || p->power_def_count >= p->power_def_cap) {
        p->error = CP_SEXPR_LIMIT;
        return;
    }
    SpPowerDef *def = &p->power_defs[p->power_def_count];
    if (!cp_copy(def->name, sizeof def->name, name)) {
        p->error = CP_SEXPR_LIMIT;
        return;
    }
    def->kind = (unsigned char)kind;
    p->power_def_count++;
}

typedef struct {
    unsigned depth;
    bool expect_head;
    bool expect_pin_type;
    bool has_power_attr;
    bool has_power_in;
} DefState;

static bool def_step(Sp *p, DefState *st, const SpToken *token)
{
    if (st->expect_pin_type) {
        st->expect_pin_type = false;
        if (token->kind != SP_ATOM) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (sp_atom_is(p, token, "power_in")) {
            st->has_power_in = true;
        }
        return true;
    }
    if (token->kind == SP_LPAREN) {
        st->depth++;
        if (st->depth > CP_MAX_SEXPR_DEPTH) {
            p->error = CP_SEXPR_DEPTH;
            return false;
        }
        st->expect_head = true;
        return true;
    }
    if (token->kind == SP_RPAREN) {
        if (st->depth == 0U) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        st->expect_head = false;
        st->depth--;
        return true;
    }
    if (!st->expect_head) {
        return true;
    }
    st->expect_head = false;
    if (token->kind != SP_ATOM) {
        return true;
    }
    if (st->depth == 2U && sp_atom_is(p, token, "power")) {
        st->has_power_attr = true;
    } else if (sp_atom_is(p, token, "pin")) {
        st->expect_pin_type = true;
    }
    return true;
}

static bool parse_lib_symbol_def(Sp *p, const char *name)
{
    DefState st = {1U, false, false, false, false};
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_EOF) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (!def_step(p, &st, &token)) {
            return false;
        }
        if (token.kind == SP_RPAREN && st.depth == 0U) {
            record_power_def(p, name, st.has_power_attr, st.has_power_in);
            return p->error == CP_SEXPR_OK;
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static bool parse_lib_symbol_group(Sp *p, const SpToken *head)
{
    if (!sp_atom_is(p, head, "symbol")) {
        return skip_to_group_end(p);
    }
    SpToken name_tok;
    if (!sp_next(p, &name_tok) || name_tok.kind != SP_STRING) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    char name[CP_SHEET_ID_CAP];
    if (!sp_token_text(p, &name_tok, name, sizeof name)) {
        return false;
    }
    return parse_lib_symbol_def(p, name);
}

static bool parse_lib_symbols(Sp *p)
{
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_RPAREN) {
            return true;
        }
        if (token.kind != SP_LPAREN) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        SpToken head;
        if (!sp_next(p, &head)
            || (head.kind != SP_ATOM && head.kind != SP_STRING)) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (!parse_lib_symbol_group(p, &head)) {
            return false;
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static bool finish_symbol(Sp *p, SymbolBuild *build, SheetParseResult *out)
{
    ParsedPart *part = &build->part;
    if (build->bound && build->instance_ref[0] != '\0'
        && !cp_copy(part->reference, CP_TEXT_CAP, build->instance_ref)) {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    if (build->instance_unit > 0U) {
        part->unit = build->instance_unit;
    }
    if (part->unit == 0U) {
        part->unit = 1U;
    }
    if (part->reference[0] == '\0' || part->library_id[0] == '\0') {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    unsigned power = power_kind_lookup(p, part->library_id);
    if (power == SP_POWER_FLAG || cp_text_is(part->library_id, "power:PWR_FLAG")) {
        return true;
    }
    if (power == SP_POWER_NET) {
        if (part->value[0] == '\0') {
            p->error = CP_SEXPR_FIELD;
            return false;
        }
        return add_label_result(p, out, CP_LABEL_POWER, part->value);
    }
    return add_part_result(p, out, part);
}

static bool handle_symbol_child(Sp *p, const char *prefix, SymbolBuild *build)
{
    char keyword[64];
    if (!sp_read_keyword(p, keyword)) {
        return false;
    }
    ParsedPart *part = &build->part;
    if (cp_text_is(keyword, "property")) {
        PropTarget targets[3] = {
            {"Reference", part->reference, CP_TEXT_CAP, CP_TEXT_NAME},
            {"Value", part->value, CP_TEXT_CAP, CP_TEXT_FIELD},
            {"Footprint", part->footprint, CP_FOOTPRINT_CAP, CP_TEXT_NAME}
        };
        return parse_property(p, targets, 3U);
    }
    if (cp_text_is(keyword, "lib_id")) {
        return parse_string_group(p, part->library_id, CP_SHEET_ID_CAP);
    }
    if (cp_text_is(keyword, "uuid")) {
        return parse_string_group(p, part->uuid, CP_UUID_CAP);
    }
    if (cp_text_is(keyword, "unit")) {
        return parse_uint_group(p, &part->unit);
    }
    if (cp_text_is(keyword, "instances")) {
        return parse_symbol_instances(p, prefix, build);
    }
    return skip_to_group_end(p);
}

static bool parse_symbol_block(Sp *p, const char *prefix, SheetParseResult *out)
{
    SymbolBuild build = {.part = {.reference = {0}, .value = {0}, .library_id = {0}, .footprint = {0}, .uuid = {0}, .unit = 0U}, .instance_ref = {0}, .instance_unit = 0U, .bound = false};
    build.instance_unit = 0U;
    build.bound = false;
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_EOF) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (token.kind == SP_RPAREN) {
            return finish_symbol(p, &build, out);
        }
        if (token.kind != SP_LPAREN) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (!handle_symbol_child(p, prefix, &build)) {
            return false;
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static bool parse_label_block(Sp *p, CpLabelKind kind, SheetParseResult *out)
{
    SpToken token;
    char name[CP_TEXT_CAP];
    if (!sp_next(p, &token) || token.kind != SP_STRING) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    if (!sp_token_text(p, &token, name, sizeof name)) {
        return false;
    }
    if (!add_label_result(p, out, kind, name)) {
        return false;
    }
    return skip_to_group_end(p);
}

static bool is_connection_item(const char *keyword)
{
    static const char *const items[5] = {
        "wire", "junction", "no_connect", "bus", "bus_entry"
    };
    for (size_t i = 0U; i < 5U; ++i) {
        if (cp_text_is(keyword, items[i])) {
            return true;
        }
    }
    return false;
}

static bool is_connection_field(const Sp *p, const SpToken *token)
{
    return (bool)(sp_atom_is(p, token, "pts") || sp_atom_is(p, token, "at")
                  || sp_atom_is(p, token, "size")
                  || sp_atom_is(p, token, "uuid"));
}

/* Read a decimal number in units of 0.0001 mm, the resolution of KiCad. Return
 * false for other text and for a number that is out of range. */
static bool token_position(const Sp *p, const SpToken *token, int64_t *value)
{
    enum { MAX_POSITION_LEN = 13, POSITION_DECIMALS = 4 };
    const char *text = &p->text[token->start];
    size_t i = token->len > 0U && text[0] == '-' ? 1U : 0U;
    bool negative = (bool)(i == 1U);
    bool point = false;
    unsigned decimals = 0U;
    size_t digits = 0U;
    int64_t total = 0;
    if (token->len > (size_t)MAX_POSITION_LEN) {
        return false;
    }
    for (; i < token->len; ++i) {
        if (text[i] == '.' && !point) {
            point = true;
            continue;
        }
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        digits++;
        int64_t digit = (int64_t)(text[i] - '0');
        if (decimals < (unsigned)POSITION_DECIMALS) {
            total = total * 10 + digit;
        } else if (decimals == (unsigned)POSITION_DECIMALS && digit >= 5) {
            total++;
        }
        decimals += point ? 1U : 0U;
    }
    for (; decimals < (unsigned)POSITION_DECIMALS; ++decimals) {
        total *= 10;
    }
    *value = negative ? -total : total;
    return (bool)(digits > 0U);
}

static void hash_connection_token(const Sp *p, const SpToken *token,
                                  uint64_t *hash)
{
    static const unsigned char separator = 0U;
    int64_t position = 0;
    if (token->kind == SP_LPAREN || token->kind == SP_RPAREN) {
        cp_hash_fnv1a_text(hash, token->kind == SP_LPAREN ? "(" : ")");
    } else if (token->kind == SP_ATOM && token_position(p, token, &position)) {
        cp_hash_fnv1a_update(hash, (const unsigned char *)&position,
                             sizeof position);
    } else {
        cp_hash_fnv1a_update(hash,
            (const unsigned char *)&p->text[token->start], token->len);
    }
    cp_hash_fnv1a_update(hash, &separator, 1U);
}

typedef struct {
    unsigned depth;
    bool expect_head;
    bool collect;
    uint64_t hash;
} ConnectionState;

static void connection_step(const Sp *p, ConnectionState *st,
                            const SpToken *token)
{
    if (token->kind == SP_LPAREN) {
        st->depth++;
        st->expect_head = true;
    } else if (st->expect_head) {
        st->expect_head = false;
        if (st->depth == 2U) {
            st->collect = is_connection_field(p, token);
        }
    }
    if (st->collect) {
        hash_connection_token(p, token, &st->hash);
    }
    if (token->kind == SP_RPAREN) {
        st->depth--;
        st->collect = (bool)(st->collect && st->depth >= 2U);
    }
}

/* Add the position and the identity of one item. Line style and size of a dot
 * are not a part of the connection. */
static bool parse_connection_item(Sp *p, const char *keyword,
                                  SheetParseResult *out)
{
    ConnectionState st = {1U, false, false, 14695981039346656037ULL};
    cp_hash_fnv1a_text(&st.hash, keyword);
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_EOF) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        connection_step(p, &st, &token);
        if (st.depth == 0U) {
            out->connection_hash += st.hash;
            out->connection_count++;
            return true;
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static bool handle_top_version(Sp *p, SheetParseResult *out)
{
    if (!parse_uint_group(p, &out->version)) {
        return false;
    }
    if (out->version == 0U) {
        p->error = CP_SEXPR_FIELD;
        return false;
    }
    return true;
}

static bool handle_top_group(Sp *p, const char *prefix, SheetParseResult *out)
{
    char keyword[64];
    if (!sp_read_keyword(p, keyword)) {
        return false;
    }
    if (cp_text_is(keyword, "version")) {
        return handle_top_version(p, out);
    }
    if (cp_text_is(keyword, "uuid")) {
        if (out->uuid[0] != '\0') {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        return parse_string_group(p, out->uuid, CP_UUID_CAP);
    }
    if (cp_text_is(keyword, "lib_symbols")) {
        return parse_lib_symbols(p);
    }
    if (cp_text_is(keyword, "sheet")) {
        return parse_sheet_block(p, prefix, out);
    }
    if (cp_text_is(keyword, "symbol")) {
        return parse_symbol_block(p, prefix, out);
    }
    if (cp_text_is(keyword, "label")) {
        return parse_label_block(p, CP_LABEL_LOCAL, out);
    }
    if (cp_text_is(keyword, "global_label")) {
        return parse_label_block(p, CP_LABEL_GLOBAL, out);
    }
    if (cp_text_is(keyword, "hierarchical_label")) {
        return parse_label_block(p, CP_LABEL_HIERARCHICAL, out);
    }
    if (is_connection_item(keyword)) {
        return parse_connection_item(p, keyword, out);
    }
    return skip_to_group_end(p);
}

static bool sp_is_ok(const Sp *p)
{
    return p->error == CP_SEXPR_OK;
}

static bool collect_power_group(Sp *scan, const SpToken *token)
{
    if (token->kind != SP_LPAREN) {
        scan->error = CP_SEXPR_MALFORMED;
        return false;
    }
    char group[64];
    if (!sp_read_keyword(scan, group)) {
        return false;
    }
    if (cp_text_is(group, "lib_symbols")) {
        return parse_lib_symbols(scan);
    }
    return skip_to_group_end(scan);
}

static CpSexprStatus collect_power_defs(const char *text, size_t len,
                                        SpPowerDef *defs, size_t *def_count)
{
    Sp scan = {.text = text, .len = len, .pos = 0U, .tokens = 0U,
        .max_tokens = CP_MAX_SHEET_TOKENS, .depth = 0U,
               .error = CP_SEXPR_OK, .power_defs = defs, .power_def_count = 0U,
               .power_def_cap = SP_MAX_POWER_DEFS, .collect_defs = true};
    char keyword[64];
    SpToken token;
    if (!sp_next(&scan, &token) || token.kind != SP_LPAREN
        || !sp_read_keyword(&scan, keyword) || !cp_text_is(keyword, "kicad_sch")) {
        return sp_is_ok(&scan) ? CP_SEXPR_MALFORMED : scan.error;
    }
    bool closed = false;
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS && !closed; ++step) {
        if (!sp_next(&scan, &token)) {
            return scan.error;
        }
        if (token.kind == SP_EOF) {
            scan.error = CP_SEXPR_MALFORMED;
            break;
        }
        closed = (bool)(token.kind == SP_RPAREN);
        if (!closed && !collect_power_group(&scan, &token)) {
            break;
        }
        if (!sp_is_ok(&scan)) {
            break;
        }
    }
    if (!closed || !sp_is_ok(&scan)) {
        return sp_is_ok(&scan) ? CP_SEXPR_MALFORMED : scan.error;
    }
    if (!sp_next(&scan, &token)) {
        return scan.error;
    }
    if (token.kind != SP_EOF) {
        return CP_SEXPR_MALFORMED;
    }
    *def_count = scan.power_def_count;
    return CP_SEXPR_OK;
}

CpSexprStatus cp_sheet_parse(const char *text, size_t len, const char *symbol_prefix,
    SheetParseResult *result)
{
    /* Too large for the stack. The engine has one thread, this function does not
     * call itself, and power_def_count limits each read to this sheet. */
    static SpPowerDef power_defs[SP_MAX_POWER_DEFS];
    if (text == NULL || len == 0U || symbol_prefix == NULL || result == NULL
        || result->children == NULL || result->parts == NULL || result->labels == NULL) {
        return CP_SEXPR_FIELD;
    }
    result->connection_hash = 0U;
    result->connection_count = 0U;
    size_t power_def_count = 0U;
    CpSexprStatus defs_status = collect_power_defs(text, len, power_defs,
                                                   &power_def_count);
    Sp p = {.text = text, .len = len, .pos = 0U, .tokens = 0U,
        .max_tokens = CP_MAX_SHEET_TOKENS, .depth = 0U,
            .error = CP_SEXPR_OK, .power_defs = power_defs,
            .power_def_count = power_def_count, .power_def_cap = SP_MAX_POWER_DEFS,
            .collect_defs = false};
    char keyword[64];
    SpToken token;
    if (!sp_next(&p, &token) || token.kind != SP_LPAREN || !sp_read_keyword(&p, keyword)
        || !cp_text_is(keyword, "kicad_sch")) {
        return sp_is_ok(&p) ? CP_SEXPR_MALFORMED : p.error;
    }
    bool closed = false;
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS && !closed; ++step) {
        if (!sp_next(&p, &token)) {
            return p.error;
        }
        if (token.kind == SP_EOF) {
            p.error = CP_SEXPR_MALFORMED;
            break;
        }
        if (token.kind == SP_RPAREN) {
            closed = true;
        } else if (token.kind != SP_LPAREN) {
            p.error = CP_SEXPR_MALFORMED;
        } else if (!handle_top_group(&p, symbol_prefix, result)) {
            return sp_is_ok(&p) ? CP_SEXPR_MALFORMED : p.error;
        }
    }
    if (!closed || !sp_is_ok(&p)) {
        return sp_is_ok(&p) ? CP_SEXPR_MALFORMED : p.error;
    }
    if (!sp_next(&p, &token)) {
        return p.error;
    }
    if (token.kind != SP_EOF) {
        return CP_SEXPR_MALFORMED;
    }
    if (result->version == 0U || result->uuid[0] == '\0') {
        return CP_SEXPR_FIELD;
    }
    if (defs_status != CP_SEXPR_OK) {
        return defs_status;
    }
    return CP_SEXPR_OK;
}

static bool header_group(Sp *p, HeaderState *state)
{
    char keyword[64];
    if (!sp_read_keyword(p, keyword)) {
        return false;
    }
    if (cp_text_is(keyword, "version")) {
        if (!parse_uint_group(p, &state->version) || state->version == 0U) {
            p->error = CP_SEXPR_FIELD;
            return false;
        }
        state->got_version = true;
        return true;
    }
    if (cp_text_is(keyword, "uuid")) {
        if (!parse_string_group(p, state->uuid, CP_UUID_CAP)) {
            return false;
        }
        state->got_uuid = true;
        return true;
    }
    return skip_to_group_end(p);
}

CpSexprStatus cp_sheet_header(const char *text, size_t len, unsigned *version,
    char uuid[CP_UUID_CAP])
{
    Sp p = {.text = text, .len = len, .pos = 0U, .tokens = 0U,
        .max_tokens = CP_MAX_SHEET_TOKENS, .depth = 0U,
            .error = CP_SEXPR_OK, .power_defs = NULL, .power_def_count = 0U,
            .power_def_cap = 0U, .collect_defs = false};
    HeaderState state = {0U, {0}, false, false};
    SpToken token;
    char keyword[64];
    if (text == NULL || len == 0U || version == NULL || uuid == NULL) {
        return CP_SEXPR_FIELD;
    }
    if (!sp_next(&p, &token) || token.kind != SP_LPAREN || !sp_read_keyword(&p, keyword)
        || !cp_text_is(keyword, "kicad_sch")) {
        return sp_is_ok(&p) ? CP_SEXPR_MALFORMED : p.error;
    }
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS
         && !(state.got_version && state.got_uuid); ++step) {
        if (!sp_next(&p, &token)) {
            return p.error;
        }
        if (token.kind == SP_EOF || token.kind == SP_RPAREN) {
            break;
        }
        if (token.kind != SP_LPAREN || !header_group(&p, &state)) {
            return sp_is_ok(&p) ? CP_SEXPR_MALFORMED : p.error;
        }
    }
    if (!state.got_version || !state.got_uuid) {
        return CP_SEXPR_FIELD;
    }
    *version = state.version;
    if (!cp_copy(uuid, CP_UUID_CAP, state.uuid)) {
        return CP_SEXPR_FIELD;
    }
    return CP_SEXPR_OK;
}

typedef struct {
    SymbolBuild build;
    char property_ref[CP_TEXT_CAP];
    bool has_property_ref;
    size_t value_start;
    size_t value_end;
    unsigned value_count;
    char value_text[CP_TEXT_CAP];
} EditScan;

static bool scan_edit_property(Sp *p, EditScan *scan)
{
    SpToken name_tok;
    SpToken value_tok;
    if (!sp_next(p, &name_tok) || name_tok.kind != SP_STRING
        || !sp_next(p, &value_tok) || value_tok.kind != SP_STRING) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    if (sp_token_equals(p, &name_tok, "Reference")) {
        if (!sp_token_text(p, &value_tok, scan->property_ref,
                           sizeof scan->property_ref)) {
            return false;
        }
        scan->has_property_ref = true;
    } else if (sp_token_equals(p, &name_tok, "Value")) {
        if (!sp_token_read(p, &value_tok, scan->value_text,
                           sizeof scan->value_text, CP_TEXT_FIELD)) {
            return false;
        }
        scan->value_start = value_tok.start;
        scan->value_end = value_tok.start + value_tok.len;
        scan->value_count++;
    }
    return skip_to_group_end(p);
}

static bool scan_edit_child(Sp *p, const char *sheet_path, EditScan *scan)
{
    char keyword[64];
    if (!sp_read_keyword(p, keyword)) {
        return false;
    }
    if (cp_text_is(keyword, "property")) {
        return scan_edit_property(p, scan);
    }
    if (cp_text_is(keyword, "instances")) {
        return parse_symbol_instances(p, sheet_path, &scan->build);
    }
    return skip_to_group_end(p);
}

static bool scan_edit_symbol_block(Sp *p, const char *sheet_path, EditScan *scan)
{
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_EOF) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (token.kind == SP_RPAREN) {
            return true;
        }
        if (token.kind != SP_LPAREN) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (!scan_edit_child(p, sheet_path, scan)) {
            return false;
        }
    }
    p->error = CP_SEXPR_TOKENS;
    return false;
}

static bool edit_resolved_reference(const EditScan *scan, char out[CP_TEXT_CAP])
{
    if (scan->build.bound && scan->build.instance_ref[0] != '\0') {
        return cp_copy(out, CP_TEXT_CAP, scan->build.instance_ref);
    }
    if (!scan->has_property_ref) {
        out[0] = '\0';
        return true;
    }
    return cp_copy(out, CP_TEXT_CAP, scan->property_ref);
}

/* Select one symbol by its reference, or by the position of its Value when
 * reference is NULL. */
typedef struct {
    const char *reference;
    size_t value_start;
} EditQuery;

typedef struct {
    size_t matches;
    CpEditSpan candidate;
    char reference[CP_TEXT_CAP];
    CpEditStatus status;
} EditAccum;

static bool edit_query_matches(const EditScan *scan, const EditQuery *query,
                               const char *resolved)
{
    if (query->reference != NULL) {
        return cp_text_is(resolved, query->reference);
    }
    return (bool)(scan->value_count > 0U
                  && scan->value_start == query->value_start);
}

static void edit_record_match(const EditScan *scan, const EditQuery *query,
                              EditAccum *acc)
{
    char resolved[CP_TEXT_CAP] = {0};
    if (!edit_resolved_reference(scan, resolved)
        || !edit_query_matches(scan, query, resolved)) {
        return;
    }
    acc->matches++;
    if (acc->matches != 1U) {
        return;
    }
    if (scan->value_count == 0U) {
        acc->status = CP_EDIT_MISSING_FIELD;
        return;
    }
    if (scan->value_count > 1U) {
        acc->status = CP_EDIT_AMBIGUOUS;
        return;
    }
    acc->candidate.content_start = scan->value_start;
    acc->candidate.content_end = scan->value_end;
    if (!cp_copy(acc->candidate.old_value, CP_TEXT_CAP, scan->value_text)
        || !cp_copy(acc->reference, CP_TEXT_CAP, resolved)) {
        acc->status = CP_EDIT_ERROR;
        return;
    }
    acc->status = CP_EDIT_FOUND;
}

static bool edit_top_head(Sp *p)
{
    char keyword[64];
    SpToken token;
    if (!sp_next(p, &token) || token.kind != SP_LPAREN) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    if (!sp_read_keyword(p, keyword) || !cp_text_is(keyword, "kicad_sch")) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    return true;
}

static bool edit_process_group(Sp *p, const char *sheet_path,
                               const EditQuery *query, EditAccum *acc)
{
    char keyword[64];
    if (!sp_read_keyword(p, keyword)) {
        return false;
    }
    if (!cp_text_is(keyword, "symbol")) {
        return skip_to_group_end(p);
    }
    EditScan scan = {0};
    if (!scan_edit_symbol_block(p, sheet_path, &scan)) {
        return false;
    }
    edit_record_match(&scan, query, acc);
    return true;
}

static bool edit_top_trailing_ok(Sp *p)
{
    SpToken token;
    if (!sp_next(p, &token)) {
        return false;
    }
    if (token.kind != SP_EOF) {
        p->error = CP_SEXPR_MALFORMED;
        return false;
    }
    return true;
}

static bool edit_top_body(Sp *p, const char *sheet_path, const EditQuery *query,
                          EditAccum *acc)
{
    bool closed = false;
    for (size_t step = 0U; step < CP_MAX_SHEET_TOKENS && !closed; ++step) {
        SpToken token;
        if (!sp_next(p, &token)) {
            return false;
        }
        if (token.kind == SP_EOF) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (token.kind == SP_RPAREN) {
            closed = true;
            continue;
        }
        if (token.kind != SP_LPAREN) {
            p->error = CP_SEXPR_MALFORMED;
            return false;
        }
        if (!edit_process_group(p, sheet_path, query, acc)) {
            return false;
        }
    }
    if (!closed) {
        p->error = CP_SEXPR_TOKENS;
        return false;
    }
    return edit_top_trailing_ok(p);
}

static CpEditStatus scan_edit_top(Sp *p, const char *sheet_path,
                                  const EditQuery *query, EditAccum *acc)
{
    if (!edit_top_head(p) || !edit_top_body(p, sheet_path, query, acc)) {
        return CP_EDIT_ERROR;
    }
    if (acc->matches > 1U) {
        return CP_EDIT_AMBIGUOUS;
    }
    if (acc->matches == 0U) {
        return CP_EDIT_NOT_FOUND;
    }
    return acc->status;
}

static CpEditStatus scan_edit_text(const char *text, size_t len,
    const char *sheet_path, const EditQuery *query, EditAccum *acc,
    CpSexprStatus *sexpr_status)
{
    Sp p = {.text = text, .len = len, .pos = 0U, .tokens = 0U,
        .max_tokens = CP_MAX_SHEET_TOKENS, .depth = 0U,
            .error = CP_SEXPR_OK, .power_defs = NULL, .power_def_count = 0U,
            .power_def_cap = 0U, .collect_defs = false};
    CpEditStatus status = scan_edit_top(&p, sheet_path, query, acc);
    if (p.error != CP_SEXPR_OK || status == CP_EDIT_ERROR) {
        *sexpr_status = p.error != CP_SEXPR_OK ? p.error : CP_SEXPR_MALFORMED;
        return CP_EDIT_ERROR;
    }
    return status;
}

CpEditStatus cp_sheet_find_value(const char *text, size_t len,
    const char *sheet_path, const char *reference, CpEditSpan *span,
    CpSexprStatus *sexpr_status)
{
    if (sexpr_status == NULL) {
        return CP_EDIT_ERROR;
    }
    *sexpr_status = CP_SEXPR_OK;
    if (text == NULL || len == 0U || sheet_path == NULL || reference == NULL
        || span == NULL) {
        *sexpr_status = CP_SEXPR_FIELD;
        return CP_EDIT_ERROR;
    }
    span->content_start = 0U;
    span->content_end = 0U;
    span->old_value[0] = '\0';
    EditQuery query = {.reference = reference, .value_start = 0U};
    EditAccum acc = {0U, {0U, 0U, {0}}, {0}, CP_EDIT_NOT_FOUND};
    CpEditStatus status = scan_edit_text(text, len, sheet_path, &query, &acc,
                                         sexpr_status);
    if (status == CP_EDIT_FOUND) {
        *span = acc.candidate;
    }
    return status;
}

CpEditStatus cp_sheet_value_reference(const char *text, size_t len,
    const char *sheet_path, size_t value_start, char reference[CP_TEXT_CAP],
    CpSexprStatus *sexpr_status)
{
    if (sexpr_status == NULL) {
        return CP_EDIT_ERROR;
    }
    *sexpr_status = CP_SEXPR_OK;
    if (text == NULL || len == 0U || sheet_path == NULL || reference == NULL) {
        *sexpr_status = CP_SEXPR_FIELD;
        return CP_EDIT_ERROR;
    }
    reference[0] = '\0';
    EditQuery query = {.reference = NULL, .value_start = value_start};
    EditAccum acc = {0U, {0U, 0U, {0}}, {0}, CP_EDIT_NOT_FOUND};
    CpEditStatus status = scan_edit_text(text, len, sheet_path, &query, &acc,
                                         sexpr_status);
    if (status == CP_EDIT_FOUND
        && !cp_copy(reference, CP_TEXT_CAP, acc.reference)) {
        return CP_EDIT_ERROR;
    }
    return status;
}

bool cp_sheet_escape_char(char value, char out[3])
{
    static const char from[4] = {'"', '\\', '\n', '\r'};
    static const char to[4] = {'"', '\\', 'n', 'r'};
    for (size_t i = 0U; i < sizeof from; ++i) {
        if (value == from[i]) {
            out[0] = '\\';
            out[1] = to[i];
            out[2] = '\0';
            return true;
        }
    }
    out[0] = value;
    out[1] = '\0';
    return false;
}

static bool encode_edit_value(const char *value, char *out, size_t cap,
                              size_t *out_len)
{
    if (value[0] == '\0' || !cp_text_clean(value, CP_TEXT_CAP, CP_TEXT_FIELD)) {
        return false;
    }
    CpText text;
    cp_text_init(&text, out, cap);
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        char escaped[3];
        (void)cp_sheet_escape_char(value[i], escaped);
        cp_text_add(&text, escaped);
    }
    *out_len = text.len;
    return (bool)!text.failed;
}

/* Move the bytes after the value. The ranges overlap, so a shorter value
 * needs the first byte first and a longer value needs the last byte first. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void move_tail(char *buffer, size_t from, size_t to, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        size_t at = to < from ? i : count - 1U - i;
        buffer[to + at] = buffer[from + at];
    }
}

CpEditStatus cp_sheet_replace_value(char *buffer, size_t cap, size_t len,
    const CpEditSpan *span, const char *new_value, size_t *new_len)
{
    char encoded[CP_TEXT_CAP * 2U] = {0};
    size_t encoded_len = 0U;
    if (buffer == NULL || span == NULL || new_value == NULL || new_len == NULL
        || cap == 0U || span->content_start > span->content_end
        || span->content_end > len) {
        return CP_EDIT_ERROR;
    }
    if (!encode_edit_value(new_value, encoded, sizeof encoded, &encoded_len)) {
        return CP_EDIT_ERROR;
    }
    size_t tail = len - span->content_end;
    size_t total = span->content_start + encoded_len + tail;
    if (total >= cap) {
        return CP_EDIT_LIMIT;
    }
    move_tail(buffer, span->content_end, span->content_start + encoded_len, tail);
    for (size_t i = 0U; i < encoded_len; ++i) {
        buffer[span->content_start + i] = encoded[i];
    }
    buffer[total] = '\0';
    *new_len = total;
    return CP_EDIT_FOUND;
}

_Static_assert((int)CP_SEXPR_TOKEN_EOF == (int)SP_EOF
                   && (int)CP_SEXPR_TOKEN_OPEN == (int)SP_LPAREN
                   && (int)CP_SEXPR_TOKEN_CLOSE == (int)SP_RPAREN
                   && (int)CP_SEXPR_TOKEN_ATOM == (int)SP_ATOM
                   && (int)CP_SEXPR_TOKEN_STRING == (int)SP_STRING,
               "Public token kinds match the internal token kinds.");

bool cp_sexpr_reader_init(CpSexprReader *reader, const char *text, size_t len, // NOLINT(bugprone-easily-swappable-parameters)
                          size_t max_tokens)
{
    if (reader == NULL || text == NULL) {
        return false;
    }
    reader->text = text;
    reader->len = len;
    reader->pos = 0U;
    reader->tokens = 0U;
    reader->max_tokens = max_tokens;
    reader->depth = 0U;
    reader->error = CP_SEXPR_OK;
    return true;
}

bool cp_sexpr_reader_next(CpSexprReader *reader, CpSexprToken *token)
{
    if (reader == NULL || token == NULL) {
        return false;
    }
    Sp p = {.text = reader->text, .len = reader->len, .pos = reader->pos,
        .tokens = reader->tokens, .max_tokens = reader->max_tokens,
        .depth = reader->depth, .error = reader->error, .power_defs = NULL,
        .power_def_count = 0U, .power_def_cap = 0U, .collect_defs = false};
    SpToken raw = {SP_EOF, 0U, 0U};
    size_t before = reader->pos;
    bool ok = sp_next(&p, &raw);
    reader->pos = p.pos;
    reader->tokens = p.tokens;
    reader->depth = p.depth;
    reader->error = p.error;
    token->kind = (CpSexprTokenKind)raw.kind;
    token->start = raw.start;
    token->len = raw.len;
    if (raw.kind == SP_LPAREN || raw.kind == SP_RPAREN) {
        token->start = p.pos > before ? p.pos - 1U : before;
        token->len = 1U;
    }
    return ok;
}

bool cp_sexpr_token_is(const CpSexprReader *reader, const CpSexprToken *token,
                       const char *word)
{
    if (reader == NULL || token == NULL || word == NULL
        || token->kind != CP_SEXPR_TOKEN_ATOM) {
        return false;
    }
    size_t i = 0U;
    while (i < token->len && word[i] != '\0'
           && reader->text[token->start + i] == word[i]) {
        i++;
    }
    return (bool)(i == token->len && word[i] == '\0');
}

CpSexprStatus cp_sexpr_token_text(const CpSexprReader *reader,
                                  const CpSexprToken *token, char *out,
                                  size_t cap)
{
    if (reader == NULL || token == NULL || out == NULL || cap == 0U
        || token->kind != CP_SEXPR_TOKEN_STRING) {
        return CP_SEXPR_FIELD;
    }
    const SpToken raw = {SP_STRING, token->start, token->len};
    return sp_decode(reader->text, &raw, out, cap);
}
