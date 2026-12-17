// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include "platform/platform.h"
#include <stdio.h>
#include <string.h>

bool copy(char *dst, size_t cap, const char *src)
{
    if (!dst || !src || !cap || cap > MAX_INPUT_BYTES + 1U) {
        return false;
    }
    for (size_t i = 0; i < cap; ++i) {
        dst[i] = src[i];
        if (src[i] == '\0') {
            return true;
        }
    }
    dst[0] = '\0';
    return false;
}

bool append(Path out, const char *suffix)
{
    if (!out || !suffix) {
        return false;
    }
    size_t used = strlen(out);
    return (bool)(used < CAP && copy(out + used, CAP - used, suffix));
}

bool decimal(Path out, uint64_t value, unsigned width)
{
    char buffer[21] = {0};
    if (!out || width > 20U) {
        return false;
    }
    for (size_t i = 20; i > 0; --i) {
        buffer[i - 1U] = (char)('0' + (int)(value % 10U));
        value /= 10U;
        if (!value && i + width <= 21U) {
            return append(out, buffer + i - 1U);
        }
    }
    return false;
}

bool join(Path dst, const char *base, const char *name)
{
    if (!dst || !base || !name || !*base || !*name) {
        return false;
    }
    return (bool)(copy(dst, CAP, base) && append(dst, "/") && append(dst, name));
}

bool load_text(Json *j, const char *file)
{
    if (!j || !file || file_state(file) != 1) {
        return false;
    }
    FILE *f = fopen(file, "rb");
    if (!f) {
        return false;
    }
    size_t n = fread(j->text, 1, MAX_INPUT_BYTES + 1U, f);
    bool ok = (bool)(n <= MAX_INPUT_BYTES && feof(f) && !ferror(f) && !memchr(j->text, 0, n));
    if (fclose(f) != 0 || !ok) {
        return false;
    }
    j->text[n] = '\0';
    return true;
}

bool json_string(FILE *f, const char *text)
{
    if (!f || !text || fputc('"', f) == EOF) {
        return false;
    }
    for (size_t i = 0; i <= MAX_INPUT_BYTES; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (!c) {
            return fputc('"', f) != EOF;
        }
        if ((c == '"' || c == '\\') && fputc('\\', f) == EOF) {
            return false;
        }
        if (c < 32U || c > 126U || fputc(c, f) == EOF) {
            return false;
        }
    }
    return false;
}

static bool digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* JSON punctuation never contains a digit. Keep numeric lexemes intact. */
static size_t digits(const char *s, size_t at)
{
    for (size_t i = at; i < MAX_INPUT_BYTES; ++i) {
        if (!digit(s[i])) {
            return i;
        }
    }
    return MAX_INPUT_BYTES;
}

static size_t numeric(const char *s, size_t at)
{
    size_t i = at;
    if (s[i] == '-') {
        ++i;
    }
    if (!digit(s[i])) {
        return 0;
    }
    i = s[i] == '0' ? i + 1U : digits(s, i);
    if (s[i] == '.') {
        ++i;
        if (!digit(s[i])) {
            return 0;
        }
        i = digits(s, i);
    }
    if (s[i] == 'E' || s[i] == 'e') {
        ++i;
        if (s[i] == '+' || s[i] == '-') {
            ++i;
        }
        if (!digit(s[i])) {
            return 0;
        }
        i = digits(s, i);
    }
    return i;
}

static char escaped(const char *s, size_t *index)
{
    const char codes[] = "\"\\/bfnrt";
    const char values[] = "\"\\/\b\f\n\r\t";
    size_t i = *index;
    if (i >= MAX_INPUT_BYTES || !s[i]) {
        return 0;
    }
    const char *match = strchr(codes, s[i]);
    if (match) {
        *index = i + 1U;
        return values[match - codes];
    }
    if (s[i] != 'u' || i > MAX_INPUT_BYTES - 5U) {
        return 0;
    }
    unsigned v = 0;
    const char hex[] = "0123456789abcdefABCDEF";
    for (size_t k = 1; k <= 4; ++k) {
        const char *p = strchr(hex, s[i + k]);
        if (!p || !*p) {
            return 0;
        }
        unsigned d = (unsigned)(p - hex);
        v = v * 16U + (d > 15U ? d - 6U : d);
    }
    *index = i + 5U;
    return (char)(v <= 127U ? v : 0U);
}

static size_t quoted(char *s, size_t start)
{
    size_t out = start;
    for (size_t i = start; i < MAX_INPUT_BYTES;) {
        char c = s[i++];
        if ((unsigned char)c < 32U) {
            return 0;
        }
        if (c == '"') {
            s[out] = '\0';
            return i;
        }
        if (c == '\\') {
            c = escaped(s, &i);
        }
        if (!c) {
            return 0;
        }
        s[out++] = c;
    }
    return 0;
}

static size_t scalar(char *s, size_t at, Token *t)
{
    if (s[at] == '"') {
        t->start = at + 1U;
        return quoted(s, t->start);
    }
    if (strncmp(s + at, "true", 4) == 0 || strncmp(s + at, "null", 4) == 0) {
        return at + 4U;
    }
    if (strncmp(s + at, "false", 5) == 0) {
        return at + 5U;
    }
    t->kind = '#';
    return numeric(s, at);
}

const char *string_at(const Json *j, size_t id)
{
    if (!j || !id || id >= j->end || j->token[id].kind != '"') {
        return NULL;
    }
    return j->text + j->token[id].start;
}

size_t field(const Json *j, size_t id, const char *name)
{
    if (!j || !name || !id || id >= j->end || j->token[id].kind != '{') {
        return 0;
    }
    size_t end = j->token[id].next;
    for (size_t i = id + 1U; i + 1U < end; i = j->token[i + 1U].next) {
        const char *key = string_at(j, i);
        if (key && strcmp(key, name) == 0) {
            return i + 1U;
        }
    }
    return 0;
}

bool number(const Json *j, size_t id, unsigned *out, unsigned limit)
{
    if (!j || !out || !id || id >= j->end || j->token[id].kind != '#') {
        return false;
    }
    size_t start = j->token[id].start;
    size_t end = digits(j->text, start);
    if (end == start || end - start > 10U || end != numeric(j->text, start)) {
        return false;
    }
    unsigned v = 0;
    for (size_t i = start; i < end; ++i) {
        unsigned d = (unsigned)(j->text[i] - '0');
        if (d > limit || v > (limit - d) / 10U) {
            return false;
        }
        v = v * 10U + d;
    }
    *out = v;
    return true;
}

typedef enum { VALUE, KEY, COLON, AFTER, FIRST } State;
typedef struct {
    size_t id;
    size_t keys;
    State state;
} Frame;

static bool add_key(Json *j, Frame *f, size_t *at)
{
    if (++f->keys > 128U || j->text[*at] != '"' || j->end >= TOKENS) {
        return false;
    }
    size_t start = *at + 1U;
    *at = quoted(j->text, start);
    j->token[f->id].next = j->end;
    if (!*at || field(j, f->id, j->text + start)) {
        return false;
    }
    j->token[j->end] = (Token){'"', start, j->end + 1U};
    ++j->end;
    f->state = COLON;
    return true;
}

static bool add_value(Json *j, Frame stack[DEPTH + 1], size_t *level, size_t *at)
{
    if (j->end >= TOKENS || *level > DEPTH || *at >= MAX_INPUT_BYTES) {
        return false;
    }
    size_t id = j->end++;
    char c = j->text[*at];
    j->token[id] = (Token){c, *at, id + 1U};
    stack[*level].state = AFTER;
    if (c == '{' || c == '[') {
        if (*level == DEPTH) {
            return false;
        }
        ++*level;
        stack[*level] = (Frame){id, 0, FIRST};
        ++*at;
    } else {
        *at = scalar(j->text, *at, &j->token[id]);
    }
    return *at != 0;
}

/* Each transition consumes at least one byte. No recursive descent. */
bool decode(Json *j)
{
    if (!j || !memchr(j->text, 0, sizeof j->text)) {
        return false;
    }
    Frame stack[DEPTH + 1] = {{0, 0, VALUE}};
    size_t level = 0;
    j->end = 1;
    j->token[0] = (Token){0};
    for (size_t at = 0; at <= MAX_INPUT_BYTES;) {
        char c = j->text[at];
        Frame *f = &stack[level];
        bool object = j->token[f->id].kind == '{';
        if (!c) {
            return (bool)(level == 0 && f->state == AFTER);
        }
        if (strchr(" \n\r\t", c)) {
            ++at;
        } else if (level && (f->state == FIRST || f->state == AFTER)
                   && c == (object ? '}' : ']')) {
            j->token[f->id].next = j->end;
            --level;
            ++at;
        } else if (f->state == AFTER && level && c == ',') {
            f->state = object ? KEY : VALUE;
            ++at;
        } else if (f->state == COLON && c == ':') {
            f->state = VALUE;
            ++at;
        } else if (((f->state == KEY || (object && f->state == FIRST)) && add_key(j, f, &at))
                   || ((f->state == VALUE || (!object && f->state == FIRST))
                       && add_value(j, stack, &level, &at))) {
            continue;
        } else {
            return false;
        }
    }
    return false;
}
