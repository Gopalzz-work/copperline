#include "json_parse.h"
#include "status.h"
#include "text.h"
#include <limits.h>

typedef enum {
    JP_VALUE = 0,
    JP_OBJ_FIRST,
    JP_OBJ_KEY,
    JP_COLON,
    JP_OBJ_COMMA,
    JP_ARR_FIRST,
    JP_ARR_COMMA,
    JP_AFTER
} JpState;

typedef enum {
    JV_STRING = 0,
    JV_NUMBER,
    JV_LITERAL
} JValueKind;

typedef struct {
    bool is_object;
    bool key_ok;
    char key[CP_NAME_CAP];
} JFrame;

typedef struct {
    const char *path;
    bool leaf;
} JpKeyPath;

enum { JP_MAX_QUERIED = 11 };

/* 0x1F cannot occur in a valid JSON key, so it preserves key boundaries. */
static const JpKeyPath project_paths[] = {
    {"meta", false},
    {"meta\037version", true},
    {"meta\037filename", true}
};

static const JpKeyPath profile_paths[] = {
    {"schema", true},
    {"adapter", true},
    {"profile_id", true},
    {"build", false},
    {"build\037version", true},
    {"build\037commit", true},
    {"libraries", false},
    {"libraries\037symbols", false},
    {"libraries\037symbols\037fingerprint", true},
    {"libraries\037footprints", false},
    {"libraries\037footprints\037fingerprint", true}
};

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    unsigned depth;
    JpState state;
    CpJsonSchema schema;
    const JpKeyPath *paths;
    size_t path_count;
    bool seen[JP_MAX_QUERIED];
    JFrame frames[CP_MAX_JSON_DEPTH];
} Jp;

typedef struct {
    JValueKind kind;
    const char *str;
    bool fits;
    bool unsigned_ok;
    unsigned number;
} JValue;

static bool jp_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static void jp_skip_ws(Jp *p)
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

static bool jp_hex(char c, unsigned *value)
{
    if (c >= '0' && c <= '9') {
        *value = (unsigned)(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        *value = (unsigned)(c - 'a') + 10U;
        return true;
    }
    if (c >= 'A' && c <= 'F') {
        *value = (unsigned)(c - 'A') + 10U;
        return true;
    }
    return false;
}

static bool jp_unicode(Jp *p, char *decoded, bool *ascii)
{
    unsigned value = 0U;
    for (unsigned i = 0U; i < 4U; ++i) {
        if (p->pos >= p->len) {
            return false;
        }
        unsigned digit = 0U;
        if (!jp_hex(p->text[p->pos++], &digit)) {
            return false;
        }
        value = (value << 4U) | digit;
    }
    if (value < 0x20U || value > 0x7EU) {
        *ascii = false;
        *decoded = '?';
        return true;
    }
    *ascii = true;
    *decoded = (char)value;
    return true;
}

static bool jp_escape(Jp *p, char *decoded, bool *ascii)
{
    char e = p->text[p->pos++];
    static const char simple[] = "\"\\/bfnrt";
    static const char values[] = "\"\\/\b\f\n\r\t";
    if (e == 'u') {
        return jp_unicode(p, decoded, ascii);
    }
    for (size_t i = 0U; i < 8U; ++i) {
        if (e == simple[i]) {
            *decoded = values[i];
            *ascii = (bool)((unsigned char)values[i] >= 32U);
            return true;
        }
    }
    return false;
}

typedef struct {
    size_t used;
    bool fits;
    bool closed;
} JpStringState;

static void jp_string_put(char *out, size_t cap, JpStringState *state, char c)
{
    if (out == NULL) {
        return;
    }
    if (state->fits && state->used + 1U < cap) {
        out[state->used] = c;
        state->used++;
        out[state->used] = '\0';
        return;
    }
    state->fits = false;
}

static bool jp_string_escape(Jp *p, char *out, size_t cap, JpStringState *state)
{
    char decoded = 0;
    bool ascii = true;
    if (p->pos >= p->len || !jp_escape(p, &decoded, &ascii)) {
        return false;
    }
    if (!ascii) {
        state->fits = false;
    }
    jp_string_put(out, cap, state, decoded);
    return true;
}

static bool jp_string_step(Jp *p, char *out, size_t cap, JpStringState *state)
{
    if (p->pos >= p->len) {
        return false;
    }
    unsigned char c = (unsigned char)p->text[p->pos++];
    if (c == (unsigned char)'"') {
        state->closed = true;
        return true;
    }
    if (c < 32U) {
        return false;
    }
    if (c == (unsigned char)'\\') {
        return jp_string_escape(p, out, cap, state);
    }
    jp_string_put(out, cap, state, (char)c);
    return true;
}

static bool jp_string(Jp *p, char *out, size_t cap, bool *fits)
{
    JpStringState state = {0U, true, false};
    if (p->pos >= p->len || p->text[p->pos] != '"') {
        return false;
    }
    p->pos++;
    size_t start = p->pos;
    if (out != NULL && cap > 0U) {
        out[0] = '\0';
    }
    for (size_t step = 0U; step < CP_MAX_TOKENS && !state.closed; ++step) {
        if (!jp_string_step(p, out, cap, &state)) {
            return false;
        }
    }
    if (!state.closed || p->pos < start + 1U) {
        return false;
    }
    if (!cp_utf8_valid(p->text + start, p->pos - 1U - start)) {
        return false;
    }
    *fits = state.fits;
    return true;
}

static bool jp_integer_digits(Jp *p, unsigned *value, bool *overflow)
{
    size_t pos = p->pos;
    unsigned result = 0U;
    while (pos < p->len && jp_digit(p->text[pos])) {
        unsigned digit = (unsigned)(p->text[pos] - '0');
        if (result > (UINT_MAX - digit) / 10U) {
            *overflow = true;
        } else {
            result = result * 10U + digit;
        }
        pos++;
    }
    p->pos = pos;
    *value = result;
    return true;
}

static bool jp_exponent(Jp *p)
{
    p->pos++;
    if (p->pos < p->len && (p->text[p->pos] == '+' || p->text[p->pos] == '-')) {
        p->pos++;
    }
    if (p->pos >= p->len || !jp_digit(p->text[p->pos])) {
        return false;
    }
    while (p->pos < p->len && jp_digit(p->text[p->pos])) {
        p->pos++;
    }
    return true;
}

static bool jp_number(Jp *p, bool *unsigned_ok, unsigned *number)
{
    bool negative = false;
    bool integer = true;
    bool overflow = false;
    unsigned value = 0U;
    if (p->pos >= p->len) {
        return false;
    }
    if (p->text[p->pos] == '-') {
        negative = true;
        p->pos++;
    }
    if (p->pos >= p->len || !jp_digit(p->text[p->pos])) {
        return false;
    }
    if (p->text[p->pos] == '0') {
        p->pos++;
        if (p->pos < p->len && jp_digit(p->text[p->pos])) {
            return false;
        }
    } else if (!jp_integer_digits(p, &value, &overflow)) {
        return false;
    }
    if (p->pos < p->len && p->text[p->pos] == '.') {
        integer = false;
        p->pos++;
        if (p->pos >= p->len || !jp_digit(p->text[p->pos])) {
            return false;
        }
        while (p->pos < p->len && jp_digit(p->text[p->pos])) {
            p->pos++;
        }
    }
    if (p->pos < p->len && (p->text[p->pos] == 'e' || p->text[p->pos] == 'E')) {
        integer = false;
        if (!jp_exponent(p)) {
            return false;
        }
    }
    *unsigned_ok = (bool)(integer && !negative && !overflow);
    *number = value;
    return true;
}

static bool jp_literal(Jp *p, const char *literal)
{
    size_t i = 0U;
    while (literal[i] != '\0') {
        if (p->pos + i >= p->len || p->text[p->pos + i] != literal[i]) {
            return false;
        }
        i++;
    }
    p->pos += i;
    return true;
}

static bool jp_push(Jp *p, bool object, JsonFacts *facts)
{
    if (p->depth >= CP_MAX_JSON_DEPTH) {
        facts->limit_exceeded = true;
        return false;
    }
    if (p->depth == 0U) {
        facts->root_object = object;
    }
    JFrame *frame = &p->frames[p->depth];
    frame->is_object = object;
    frame->key_ok = true;
    frame->key[0] = '\0';
    p->depth++;
    return true;
}

static bool jp_path(const Jp *p, char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    for (unsigned i = 0U; i < p->depth; ++i) {
        const JFrame *frame = &p->frames[i];
        if (!frame->is_object || !frame->key_ok) {
            return false;
        }
        if (i > 0U) {
            cp_text_char(&text, '\037');
        }
        cp_text_add(&text, frame->key);
    }
    if (text.failed) {
        return false;
    }
    return true;
}

static void capture_string(JsonFacts *facts, bool *has, char *dst, size_t cap,
                           const JValue *value)
{
    if (*has) {
        facts->duplicate = true;
        return;
    }
    if (value->kind != JV_STRING || !value->fits || !cp_printable(value->str)
        || !cp_copy(dst, cap, value->str)) {
        facts->invalid = true;
        return;
    }
    *has = true;
}

static void capture_uint(JsonFacts *facts, bool *has, unsigned *dst,
                         const JValue *value)
{
    if (*has) {
        facts->duplicate = true;
        return;
    }
    if (value->kind != JV_NUMBER || !value->unsigned_ok || value->number > 99999999U) {
        facts->invalid = true;
        return;
    }
    *has = true;
    *dst = value->number;
}

static void capture_project(JsonFacts *facts, const char *path, const JValue *value)
{
    if (cp_text_is(path, "meta\037version")) {
        capture_uint(facts, &facts->has_project_version,
                           &facts->project_version, value);
    } else if (cp_text_is(path, "meta\037filename")) {
        capture_string(facts, &facts->has_project_filename,
                             facts->project_filename, CP_NAME_CAP, value);
    }
}

static void capture_profile(JsonFacts *facts, const char *path, const JValue *value)
{
    if (cp_text_is(path, "schema")) {
        capture_string(facts, &facts->has_schema, facts->schema, sizeof facts->schema, value);
    } else if (cp_text_is(path, "adapter")) {
        capture_string(facts, &facts->has_adapter, facts->adapter, sizeof facts->adapter, value);
    } else if (cp_text_is(path, "profile_id")) {
        capture_string(facts, &facts->has_profile_id, facts->profile_id,
                             sizeof facts->profile_id, value);
    } else if (cp_text_is(path, "build\037version")) {
        capture_string(facts, &facts->has_build_version, facts->build_version,
                             sizeof facts->build_version, value);
    } else if (cp_text_is(path, "build\037commit")) {
        capture_string(facts, &facts->has_build_commit, facts->build_commit,
                             sizeof facts->build_commit, value);
    } else if (cp_text_is(path, "libraries\037symbols\037fingerprint")) {
        capture_string(facts, &facts->has_symbols_fp, facts->symbols_fingerprint,
                             sizeof facts->symbols_fingerprint, value);
    } else if (cp_text_is(path, "libraries\037footprints\037fingerprint")) {
        capture_string(facts, &facts->has_footprints_fp,
                             facts->footprints_fingerprint,
                             sizeof facts->footprints_fingerprint, value);
    }
}

static void capture_by_schema(JsonFacts *facts, CpJsonSchema schema, const char *path,
                              const JValue *value)
{
    if (schema == CP_JSON_PROJECT) {
        capture_project(facts, path, value);
    } else if (schema == CP_JSON_PROFILE) {
        capture_profile(facts, path, value);
    }
}

static bool jp_scalar(Jp *p, JsonFacts *facts)
{
    if (p->pos >= p->len) {
        return false;
    }
    char str[CP_NAME_CAP];
    JValue value = {JV_LITERAL, NULL, false, false, 0U};
    char c = p->text[p->pos];
    bool ok = false;
    if (c == '"') {
        value.kind = JV_STRING;
        value.str = str;
        ok = jp_string(p, str, sizeof str, &value.fits);
    } else if (c == '-' || jp_digit(c)) {
        value.kind = JV_NUMBER;
        ok = jp_number(p, &value.unsigned_ok, &value.number);
    } else if (c == 't') {
        ok = jp_literal(p, "true");
    } else if (c == 'f') {
        ok = jp_literal(p, "false");
    } else if (c == 'n') {
        ok = jp_literal(p, "null");
    }
    if (!ok) {
        return false;
    }
    char path[160];
    if (jp_path(p, path, sizeof path)) {
        capture_by_schema(facts, p->schema, path, &value);
    }
    return true;
}

static int jp_find_path(const Jp *p, const char *path)
{
    for (size_t i = 0U; i < p->path_count; ++i) {
        if (cp_text_is(path, p->paths[i].path)) {
            return (int)i;
        }
    }
    return -1;
}

static void jp_note_key(Jp *p, JsonFacts *facts)
{
    char path[160];
    if (p->paths == NULL || !jp_path(p, path, sizeof path)) {
        return;
    }
    int index = jp_find_path(p, path);
    if (index < 0) {
        return;
    }
    if (p->seen[(size_t)index]) {
        facts->duplicate = true;
    } else {
        p->seen[(size_t)index] = true;
    }
}

static void jp_container_value(Jp *p, JsonFacts *facts)
{
    char path[160];
    if (p->paths == NULL || !jp_path(p, path, sizeof path)) {
        return;
    }
    int index = jp_find_path(p, path);
    if (index >= 0 && p->paths[(size_t)index].leaf) {
        facts->invalid = true;
    }
}

static bool jp_start_value(Jp *p, JsonFacts *facts)
{
    if (p->pos >= p->len) {
        return false;
    }
    char c = p->text[p->pos];
    if (c == '{') {
        jp_container_value(p, facts);
        p->pos++;
        if (!jp_push(p, true, facts)) {
            return false;
        }
        p->state = JP_OBJ_FIRST;
        return true;
    }
    if (c == '[') {
        jp_container_value(p, facts);
        p->pos++;
        if (!jp_push(p, false, facts)) {
            return false;
        }
        p->state = JP_ARR_FIRST;
        return true;
    }
    if (!jp_scalar(p, facts)) {
        return false;
    }
    p->state = JP_AFTER;
    return true;
}

static bool jp_key(Jp *p, JsonFacts *facts)
{
    if (p->pos >= p->len) {
        return false;
    }
    JFrame *frame = &p->frames[p->depth - 1U];
    if (p->text[p->pos] == '}' && p->state == JP_OBJ_FIRST) {
        p->pos++;
        p->depth--;
        p->state = JP_AFTER;
        return true;
    }
    if (p->text[p->pos] != '"') {
        return false;
    }
    frame->key_ok = true;
    if (!jp_string(p, frame->key, sizeof frame->key, &frame->key_ok)) {
        return false;
    }
    jp_note_key(p, facts);
    p->state = JP_COLON;
    return true;
}

static bool jp_after_value(Jp *p, bool *done)
{
    if (p->depth == 0U) {
        *done = true;
        return true;
    }
    p->state = p->frames[p->depth - 1U].is_object ? JP_OBJ_COMMA : JP_ARR_COMMA;
    return true;
}

static bool jp_comma_or_end(Jp *p, bool *done, bool is_object)
{
    char close = is_object ? '}' : ']';
    if (p->pos >= p->len || p->depth == 0U) {
        return false;
    }
    char c = p->text[p->pos];
    if (c == ',') {
        p->pos++;
        p->state = is_object ? JP_OBJ_KEY : JP_VALUE;
        return true;
    }
    if (c == close) {
        p->pos++;
        p->depth--;
        return jp_after_value(p, done);
    }
    return false;
}

static bool jp_step(Jp *p, JsonFacts *facts, bool *done)
{
    jp_skip_ws(p);
    if (p->pos >= p->len) {
        return false;
    }
    switch (p->state) {
    case JP_VALUE:
    case JP_ARR_FIRST:
        if (p->state == JP_ARR_FIRST && p->text[p->pos] == ']') {
            p->pos++;
            p->depth--;
            return jp_after_value(p, done);
        }
        return jp_start_value(p, facts);
    case JP_OBJ_FIRST:
    case JP_OBJ_KEY:
        return jp_key(p, facts);
    case JP_COLON:
        if (p->text[p->pos] != ':') {
            return false;
        }
        p->pos++;
        p->state = JP_VALUE;
        return true;
    case JP_OBJ_COMMA:
        return jp_comma_or_end(p, done, true);
    case JP_ARR_COMMA:
        return jp_comma_or_end(p, done, false);
    case JP_AFTER:
        return jp_after_value(p, done);
    default:
        return false;
    }
}

void cp_json_facts_init(JsonFacts *facts)
{
    facts->root_object = false;
    facts->invalid = false;
    facts->duplicate = false;
    facts->limit_exceeded = false;
    facts->has_project_version = false;
    facts->project_version = 0U;
    facts->has_project_filename = false;
    facts->project_filename[0] = '\0';
    facts->has_schema = false;
    facts->schema[0] = '\0';
    facts->has_adapter = false;
    facts->adapter[0] = '\0';
    facts->has_profile_id = false;
    facts->profile_id[0] = '\0';
    facts->has_build_version = false;
    facts->build_version[0] = '\0';
    facts->has_build_commit = false;
    facts->build_commit[0] = '\0';
    facts->has_symbols_fp = false;
    facts->symbols_fingerprint[0] = '\0';
    facts->has_footprints_fp = false;
    facts->footprints_fingerprint[0] = '\0';
}

bool cp_json_parse(const char *text, size_t len, CpJsonSchema schema,
                   JsonFacts *facts)
{
    Jp parser = {NULL, 0U, 0U, 0U, JP_VALUE, schema, NULL, 0U, {false},
                 {{false, false, {0}}}};
    if (text == NULL || facts == NULL || len == 0U
        || (schema != CP_JSON_PROJECT && schema != CP_JSON_PROFILE)) {
        return false;
    }
    cp_json_facts_init(facts);
    parser.text = text;
    parser.len = len;
    parser.state = JP_VALUE;
    parser.schema = schema;
    if (schema == CP_JSON_PROJECT) {
        parser.paths = project_paths;
        parser.path_count = sizeof project_paths / sizeof project_paths[0];
    } else {
        parser.paths = profile_paths;
        parser.path_count = sizeof profile_paths / sizeof profile_paths[0];
    }
    bool done = false;
    for (size_t step = 0U; step < CP_MAX_TOKENS && !done; ++step) {
        if (!jp_step(&parser, facts, &done)) {
            return false;
        }
    }
    if (!done) {
        facts->limit_exceeded = true;
        return false;
    }
    jp_skip_ws(&parser);
    return parser.pos == parser.len;
}
