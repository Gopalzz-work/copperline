#include "symbol_inputs.h"
#include "text.h"

typedef enum {
    GROUP_OTHER = 0,
    GROUP_UUID = 1,
    GROUP_HIDE = 2,
    GROUP_EFFECTS = 3,
    GROUP_POWER = 4,
    GROUP_TEXT = 5,
    GROUP_PROPERTY = 6,
    GROUP_PIN = 7,
    GROUP_NAME = 8,
    GROUP_NUMBER = 9,
    GROUP_SYMBOL = 10,
    GROUP_POINTS = 11
} Group;

enum { MAX_LEVELS = 32 };

/* An open group. own has its word and its values, and sum has its groups without
 * their order. first and second are the first two values. */
typedef struct {
    Group group;
    uint64_t own;
    uint64_t sum;
    uint64_t first;
    uint64_t second;
    size_t values;
    bool hidden;
    /* A pin: its name and its number. */
    uint64_t name;
    uint64_t number;
} Level;

typedef struct {
    const CpProjectInputs *project;
    const CpSexprReader *r;
    CpSymbolInputs *out;
    Level levels[MAX_LEVELS];
    size_t top;
} Walk;

static uint64_t hash_text(const char *text)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, text);
    return hash;
}

static Group group_of(const CpSexprReader *r, const CpSexprToken *token)
{
    static const struct {
        const char *word;
        Group group;
    } words[] = {{"uuid", GROUP_UUID}, {"hide", GROUP_HIDE},
        {"effects", GROUP_EFFECTS}, {"power", GROUP_POWER},
        {"text", GROUP_TEXT}, {"text_box", GROUP_TEXT},
        {"property", GROUP_PROPERTY}, {"pin", GROUP_PIN}, {"name", GROUP_NAME},
        {"number", GROUP_NUMBER}, {"symbol", GROUP_SYMBOL},
        {"pts", GROUP_POINTS}};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_sexpr_token_is(r, token, words[i].word)) {
            return words[i].group;
        }
    }
    return GROUP_OTHER;
}

/* "~" is the empty text in a file before KiCad 10. */
static uint64_t hash_token(const CpSexprReader *r, const CpSexprToken *token)
{
    const char *text = &r->text[token->start];
    uint64_t hash = CP_HASH_START;
    if (token->len != 1U || text[0] != '~') {
        cp_hash_fnv1a_update(&hash, (const unsigned char *)text, token->len);
    }
    return hash;
}

/* A value of the open group. */
static void add_value(Walk *w, const CpSexprToken *token)
{
    Level *own = &w->levels[w->top];
    const uint64_t value = hash_token(w->r, token);
    if (own->group == GROUP_HIDE) {
        own->hidden = cp_sexpr_token_is(w->r, token, "yes");
        return;
    }
    if (token->kind == CP_SEXPR_TOKEN_ATOM
        && cp_sexpr_token_is(w->r, token, "hide")) {
        own->hidden = true;
        return;
    }
    if (own->group == GROUP_POWER && cp_sexpr_token_is(w->r, token, "global")) {
        return;
    }
    own->first = own->values == 0U ? value : own->first;
    own->second = own->values == 1U ? value : own->second;
    own->values++;
    cp_input_number(&own->own, value);
    if (own->group == GROUP_TEXT) {
        cp_text_inputs_add(w->project, &w->out->texts,
                           &w->r->text[token->start], token->len);
    }
}

/* KiCad writes these also if a file does not have them. */
static bool is_usual(const Level *own, const char *text, size_t length)
{
    static const char *const usual[] = {"exclude_from_sim no", "in_bom yes",
        "on_board yes", "in_pos_files yes",
        "duplicate_pin_numbers_are_jumpers no", "embedded_fonts no",
        "show_name no", "do_not_autoplace no"};
    for (size_t i = 0U; i < sizeof usual / sizeof usual[0]
                        && own->values == 1U && own->sum == 0U; ++i) {
        size_t at = 0U;
        while (at < length && usual[i][at] == text[at]) {
            at++;
        }
        if (at == length && usual[i][at] == '\0') {
            return true;
        }
    }
    return false;
}

static void close_pin(Walk *w, const Level *own)
{
    uint64_t hash = own->first;
    cp_input_number(&hash, own->name);
    cp_input_number(&hash, own->number);
    /* The group of the unit is below the definition. */
    cp_input_number(&hash, w->levels[w->top > 0U ? 1U : 0U].first);
    cp_hash_add(&w->out->pins, hash);
}

/* The group at the top closed. usual says that its value says nothing. */
static void close_group(Walk *w, bool usual)
{
    if (w->top == 0U) {
        return; /* The definition itself. */
    }
    const Level own = w->levels[w->top];
    uint64_t hash = own.own;
    Level *above = &w->levels[w->top - 1U];
    w->top--;
    if (own.group == GROUP_PIN) {
        close_pin(w, &own);
    } else if (own.group == GROUP_NAME) {
        above->name = own.first;
    } else if (own.group == GROUP_NUMBER) {
        above->number = own.first;
    } else if (own.group == GROUP_SYMBOL) {
        uint64_t unit = CP_HASH_START;
        cp_input_number(&unit, own.first);
        cp_hash_add(&w->out->pins, unit);
    }
    const bool lifted = (bool)(own.group == GROUP_HIDE
                               || own.group == GROUP_EFFECTS);
    above->hidden = (bool)(above->hidden || (lifted && own.hidden));
    if (own.group == GROUP_PROPERTY && own.first == hash_text("ki_fp_filters")) {
        w->out->filters = own.second;
    }
    if (usual || own.group == GROUP_UUID || own.group == GROUP_HIDE
        || (own.group == GROUP_PROPERTY && own.second == CP_HASH_START)) {
        return;
    }
    cp_input_number(&hash, own.sum);
    cp_input_number(&hash, own.hidden && !lifted ? 1U : 0U);
    if (above->group == GROUP_POINTS) {
        /* The points of a shape have an order. */
        cp_input_number(&above->own, hash);
        return;
    }
    cp_hash_add(&above->sum, hash);
}

/* Read the word of a new group into token. */
static CpKlibStatus open_group(Walk *w, CpSexprReader *r, CpSexprToken *token)
{
    const Level empty = {GROUP_OTHER, CP_HASH_START, 0U, 0U, 0U, 0U, false, 0U,
                         0U};
    const CpKlibStatus status = cp_walk_next(r, token);
    if (status != CP_KLIB_OK || token->kind != CP_SEXPR_TOKEN_ATOM) {
        return status != CP_KLIB_OK ? status : CP_KLIB_MALFORMED;
    }
    if (w->top + 1U >= (size_t)MAX_LEVELS) {
        return CP_KLIB_LIMIT;
    }
    w->top++;
    w->levels[w->top] = empty;
    w->levels[w->top].group = group_of(w->r, token);
    w->levels[w->top].own = hash_token(w->r, token);
    return CP_KLIB_OK;
}

static CpKlibStatus read_groups(Walk *w, CpSexprReader *r)
{
    /* The place of the word of the last group. */
    size_t start = 0U;
    const unsigned depth = r->depth;
    while (r->depth >= depth) {
        CpSexprToken token;
        CpKlibStatus status = cp_walk_next(r, &token);
        if (status == CP_KLIB_OK && token.kind == CP_SEXPR_TOKEN_OPEN) {
            status = open_group(w, r, &token);
            start = token.start;
        } else if (status == CP_KLIB_OK
                   && token.kind == CP_SEXPR_TOKEN_CLOSE) {
            close_group(w, is_usual(&w->levels[w->top], &r->text[start],
                                    token.start - start));
        } else if (status == CP_KLIB_OK) {
            add_value(w, &token);
        }
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_OK;
}

CpKlibStatus cp_symbol_inputs_read(const CpProjectInputs *project,
                                   CpSexprReader *reader, CpSymbolInputs *out,
                                   char *scratch, size_t cap)
{
    const CpSymbolInputs empty = {0U, CP_HASH_START, 0U, 0U, {0U, false, false}};
    CpSexprReader name = *reader;
    Walk w = {.project = project, .r = reader, .out = out};
    *out = empty;
    w.levels[0].group = GROUP_SYMBOL;
    w.levels[0].own = CP_HASH_START;
    CpKlibStatus status = cp_walk_text(&name, scratch, cap);
    if (status != CP_KLIB_OK) {
        return status;
    }
    out->name = hash_text(scratch);
    status = read_groups(&w, reader);
    out->all = w.levels[0].own;
    cp_input_number(&out->all, w.levels[0].sum);
    cp_input_number(&out->all, w.levels[0].hidden ? 1U : 0U);
    return status;
}
