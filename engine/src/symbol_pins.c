#include "symbol_pins.h"
#include "text.h"

/* Another program can write the file, so each step is bounded. */

static CpKlibStatus take_token(CpSexprReader *r, CpSexprToken *out)
{
    const CpKlibStatus status = cp_walk_next(r, out);
    return status == CP_KLIB_OK && out->kind != CP_SEXPR_TOKEN_ATOM
            && out->kind != CP_SEXPR_TOKEN_STRING
        ? CP_KLIB_MALFORMED : status;
}

/* Leave the child group, also when its content was read to the end. */
static CpKlibStatus leave(CpSexprReader *r, unsigned depth, CpKlibStatus status)
{
    return status == CP_KLIB_OK && r->depth > depth
        ? cp_walk_skip(r, depth + 1U) : status;
}

/* Take the last number from the name of a unit, which is BASE_UNIT_STYLE. */
static bool take_number(const char *text, size_t start, size_t *end, // NOLINT(bugprone-easily-swappable-parameters)
                        unsigned *out)
{
    size_t at = *end;
    unsigned value = 0U;
    unsigned scale = 1U;
    while (at > start && *end - at < 9U && text[at - 1U] >= '0'
           && text[at - 1U] <= '9') {
        at--;
        value += scale * (unsigned)(text[at] - '0');
        scale *= 10U;
    }
    if (at == *end || at == start || text[at - 1U] != '_') {
        return false;
    }
    *out = value;
    *end = at - 1U;
    return true;
}

/* KiCad reads no object of a sheet that has another name of a unit. */
static CpKlibStatus open_unit(CpSymbolPins *p)
{
    CpSexprToken name;
    const CpKlibStatus status = take_token(&p->reader, &name);
    if (status != CP_KLIB_OK) {
        return status;
    }
    const char *text = p->reader.text;
    size_t end = name.start + name.len;
    if (!take_number(text, name.start, &end, &p->style)
        || !take_number(text, name.start, &end, &p->unit)) {
        return CP_KLIB_MALFORMED;
    }
    p->in_unit = true;
    p->depth++;
    return CP_KLIB_OK;
}

/* A group (hide yes), or the word hide of an earlier format. */
static CpKlibStatus take_hide(CpSexprReader *r, bool *hidden)
{
    CpSexprToken token;
    const CpKlibStatus status = cp_walk_next(r, &token);
    *hidden = (bool)(status == CP_KLIB_OK
                     && !cp_sexpr_token_is(r, &token, "no"));
    return status;
}

static CpKlibStatus take_pin_word(CpSexprReader *r, const char *word,
                                  CpSymbolPin *pin)
{
    if (cp_text_is(word, "at")) {
        return cp_walk_point(r, &pin->x, &pin->y);
    }
    if (cp_text_is(word, "name")) {
        return take_token(r, &pin->name);
    }
    if (cp_text_is(word, "number")) {
        return take_token(r, &pin->number);
    }
    return cp_text_is(word, "hide") ? take_hide(r, &pin->hidden) : CP_KLIB_OK;
}

/* The words of the pin before its first group: the type, the shape, and in an
 * earlier format hide. */
static CpKlibStatus take_pin_start(CpSexprReader *r, CpSymbolPin *pin)
{
    CpSexprToken token;
    CpKlibStatus status = take_token(r, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    pin->type = cp_pin_type_parse(&r->text[token.start], token.len);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK; ++i) {
        CpSexprReader ahead = *r;
        status = cp_walk_next(&ahead, &token);
        if (status != CP_KLIB_OK || token.kind != CP_SEXPR_TOKEN_ATOM) {
            break;
        }
        pin->hidden = (bool)(pin->hidden || cp_sexpr_token_is(r, &token, "hide"));
        *r = ahead;
    }
    return pin->type == CP_PIN_TYPE_NONE ? CP_KLIB_MALFORMED : status;
}

static CpKlibStatus take_pin(CpSymbolPins *p, CpSymbolPin *pin)
{
    char word[CP_WALK_WORD_CAP];
    CpSexprReader *r = &p->reader;
    const unsigned depth = r->depth;
    cp_zero_bytes(pin, sizeof *pin);
    pin->start = r->pos;
    pin->unit = p->in_unit ? p->unit : 0U;
    pin->style = p->in_unit ? p->style : 0U;
    CpKlibStatus status = take_pin_start(r, pin);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(r, word);
        status = status == CP_KLIB_OK ? take_pin_word(r, word, pin) : status;
        status = leave(r, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* KiCad writes (power global) or (power local), and older files (power). */
static CpKlibStatus take_power(CpSymbolPins *p)
{
    CpSexprToken token;
    const CpKlibStatus status = cp_walk_next(&p->reader, &token);
    p->power = true;
    p->power_local = (bool)(status == CP_KLIB_OK
                            && cp_sexpr_token_is(&p->reader, &token, "local"));
    return status;
}

void cp_symbol_pins_start(CpSymbolPins *pins, const CpSexprReader *reader)
{
    cp_zero_bytes(pins, sizeof *pins);
    pins->reader = *reader;
    pins->depth = reader->depth;
}

CpKlibStatus cp_symbol_pins_next(CpSymbolPins *pins, CpSymbolPin *pin)
{
    char word[CP_WALK_WORD_CAP];
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS; ++i) {
        CpKlibStatus status = cp_walk_child(&pins->reader, word);
        if (status == CP_KLIB_END && pins->in_unit) {
            pins->in_unit = false;
            pins->depth--;
            continue;
        }
        if (status == CP_KLIB_OK && cp_text_is(word, "pin")) {
            return take_pin(pins, pin);
        }
        if (status == CP_KLIB_OK && !pins->in_unit
            && cp_text_is(word, "symbol")) {
            status = open_unit(pins);
        } else if (status == CP_KLIB_OK) {
            status = !pins->in_unit && cp_text_is(word, "power")
                ? take_power(pins) : status;
            status = leave(&pins->reader, pins->depth, status);
        }
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_LIMIT;
}

CpSexprStatus cp_symbol_text(const CpSexprReader *reader,
                             const CpSexprToken *token, char *out, size_t cap)
{
    if (token->kind != CP_SEXPR_TOKEN_ATOM) {
        return cp_sexpr_token_text(reader, token, out, cap);
    }
    if (token->len >= cap) {
        return CP_SEXPR_LIMIT;
    }
    for (size_t i = 0U; i < token->len; ++i) {
        out[i] = reader->text[token->start + i];
    }
    out[token->len] = '\0';
    return CP_SEXPR_OK;
}

/* (alternate NAME TYPE SHAPE) */
static CpPinType alternate_type(CpSexprReader *r, const char *name,
                                char *scratch, size_t cap)
{
    CpSexprToken own;
    CpSexprToken type;
    if (take_token(r, &own) != CP_KLIB_OK || take_token(r, &type) != CP_KLIB_OK
        || cp_symbol_text(r, &own, scratch, cap) != CP_SEXPR_OK
        || !cp_text_is(scratch, name)) {
        return CP_PIN_TYPE_NONE;
    }
    return cp_pin_type_parse(&r->text[type.start], type.len);
}

CpPinType cp_symbol_pin_alternate(const CpSexprReader *reader, size_t start,
                                  const char *name, char *scratch, size_t cap)
{
    char word[CP_WALK_WORD_CAP];
    CpSexprReader r = *reader;
    CpPinType found = CP_PIN_TYPE_NONE;
    r.pos = start;
    r.tokens = 0U;
    const unsigned depth = r.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS && status == CP_KLIB_OK
                        && found == CP_PIN_TYPE_NONE; ++i) {
        status = cp_walk_child(&r, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "alternate")) {
            found = alternate_type(&r, name, scratch, cap);
        }
        status = leave(&r, depth, status);
    }
    return found;
}
