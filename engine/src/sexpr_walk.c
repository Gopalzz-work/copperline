#include "sexpr_walk.h"
#include "requirements_internal.h"

static CpKlibStatus cp_walk_status(const CpSexprReader *r)
{
    if (r->error == CP_SEXPR_TOKENS || r->error == CP_SEXPR_LIMIT
        || r->error == CP_SEXPR_DEPTH) {
        return CP_KLIB_LIMIT;
    }
    return CP_KLIB_MALFORMED;
}

CpKlibStatus cp_walk_next(CpSexprReader *r, CpSexprToken *token)
{
    if (!cp_sexpr_reader_next(r, token)) {
        return cp_walk_status(r);
    }
    return token->kind == CP_SEXPR_TOKEN_EOF ? CP_KLIB_MALFORMED : CP_KLIB_OK;
}

/* Read tokens until the depth is below the depth of the open group. */
CpKlibStatus cp_walk_skip(CpSexprReader *r, unsigned depth)
{
    for (size_t step = 0U; step < r->max_tokens; ++step) {
        if (r->depth < depth) {
            return CP_KLIB_OK;
        }
        CpSexprToken token;
        CpKlibStatus status = cp_walk_next(r, &token);
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_LIMIT;
}

/* Read the next child of a group. END means that the group closed. A child
 * group leaves the reader after its keyword and gives CP_KLIB_OK. Atoms and
 * strings between the children are not used. */
CpKlibStatus cp_walk_child(CpSexprReader *r, char keyword[CP_WALK_WORD_CAP])
{
    for (size_t step = 0U; step < r->max_tokens; ++step) {
        CpSexprToken token;
        CpKlibStatus status = cp_walk_next(r, &token);
        if (status != CP_KLIB_OK) {
            return status;
        }
        if (token.kind == CP_SEXPR_TOKEN_CLOSE) {
            return CP_KLIB_END;
        }
        if (token.kind != CP_SEXPR_TOKEN_OPEN) {
            continue;
        }
        status = cp_walk_next(r, &token);
        if (status != CP_KLIB_OK) {
            return status;
        }
        if (token.kind != CP_SEXPR_TOKEN_ATOM
            || token.len >= (size_t)CP_WALK_WORD_CAP) {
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

CpKlibStatus cp_walk_text(CpSexprReader *r, char *out, size_t cap)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    CpSexprStatus text = cp_sexpr_token_text(r, &token, out, cap);
    if (text == CP_SEXPR_LIMIT) {
        return CP_KLIB_LIMIT;
    }
    return text == CP_SEXPR_OK ? CP_KLIB_OK : CP_KLIB_MALFORMED;
}

CpKlibStatus cp_walk_length(CpSexprReader *r, int64_t *out)
{
    /* A0 is 1189 mm wide. The limit keeps all products of two lengths in 64
     * bits. */
    const int64_t limit = 1250000000;
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(r, &token);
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

CpKlibStatus cp_walk_point(CpSexprReader *r, int64_t *x, int64_t *y)
{
    CpKlibStatus status = cp_walk_length(r, x);
    return status == CP_KLIB_OK ? cp_walk_length(r, y) : status;
}

CpKlibStatus cp_walk_version(CpSexprReader *r, unsigned *out)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(r, &token);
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

CpKlibStatus cp_walk_open(CpSexprReader *r, const char *text, size_t len,
                              const char *word)
{
    if (!cp_sexpr_reader_init(r, text, len, (size_t)CP_KLIB_MAX_TOKENS)) {
        return CP_KLIB_MALFORMED;
    }
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(r, &token);
    if (status != CP_KLIB_OK || token.kind != CP_SEXPR_TOKEN_OPEN) {
        return status == CP_KLIB_OK ? CP_KLIB_MALFORMED : status;
    }
    status = cp_walk_next(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    return cp_sexpr_token_is(r, &token, word) ? CP_KLIB_OK : CP_KLIB_FORMAT;
}

/* Only white space can follow the root group. */
CpKlibStatus cp_walk_close(CpSexprReader *r)
{
    CpSexprToken token;
    if (!cp_sexpr_reader_next(r, &token)) {
        return cp_walk_status(r);
    }
    return token.kind == CP_SEXPR_TOKEN_EOF ? CP_KLIB_OK : CP_KLIB_MALFORMED;
}
